# Meridian — Backlog

Living checklist. Update statuses in place; add notes inline; correct tiering freely (log the
why in CHANGELOG.md). IDs are **stable forever** — they track scope items across sessions even
before an effect has a name.

**Status legend**: `[ ]` not started · `[~]` in progress · `[x]` done (meets full DoD) ·
`[!]` blocked (say why) · `[-]` dropped (say why)

**Naming policy**: display names + match names are chosen at implementation time, following
ARCHITECTURE §1 (originality rules; `MRD_` prefix; generator enforces uniqueness/length).
Descriptors below are functional scope, not names. Only Tier 0 is pre-named.

**Definition of Done (per effect)** — from the brief, all required:
builds warning-clean on both platforms · rect behavior verified per archetype · correct at
8/16/32bpc (golden tests) · GPU matches CPU within manifest epsilon, CPU fallback verified
with GPU disabled in-host · passes thread-safety analyzer, `SUPPORTS_THREADED_RENDERING` set
truthfully · PiPL complete, unique match name · sensible defaults/labels · one-paragraph doc
fragment + changelog line · QA_CHECKLIST.md pass.

Scope counts: T0 13 · T1 17 · T2 29 · T3 37 · T4 50 · T5 14 · T6 28 · T7 17 · T8 60 · T9 9
≈ **274 effects** (+ infrastructure). Matches the ~270+ target; the 296-entry scope catalog
collapses via shared engines (dissolves/wipes) and dedupes noted inline.

---

## INF — Infrastructure (not effects; ordering constraints noted)

- [x] INF-01 Repo scaffold: `suite.toml`, CMake skeleton, `tools/gen.py` v1 (manifest →
      pipl.r + effect_gen.h w/ static_asserts + registration.cpp + effect.cmake),
      `new_effect.py`, `deploy_mac.sh` — *done 2026-07-07; PiPL verified via DeRez*
- [~] INF-02 `mrd_core` foundations: ImageView + depth traits + separable blur done
      (2026-07-07); *2026-09-26: warp/remap engine (`mrd/warp.h`: premultiplied bilinear
      sampler, Transparent/Repeat/Mirror/Hold edges, 2x2 AA, map sentinel; device mirror;
      aegl/warp_effect.h pad policy) + `mrd/convert.h` (32f intermediates rule).* Still to
      come: bicubic, generic convolution, color conversions
- [~] INF-03 Deterministic noise/hash library. *First slice done 2026-07-15 (ed53fb8):
      `core/mrd/noise.h` — 32-bit integer hash, triangular noise, cell-size value noise;
      GPU/CPU bit-identical (measured 0 error). Still to come for texture tiers: gradient/
      simplex-style noise + FBM.*
- [~] INF-04 Transition engine. *v1 done 2026-07-16 (131acae): field → softness-compensated
      matte → exact-endpoint mix; nullable bounds-guarded inputs; two_input archetype in
      aegl (4e2a1ee: Layer param, dual checkout, union rects). Still to come with Tier 8:
      shared transition param-block conventions, dissolve-through-X composition pattern.*
- [~] INF-05 `mrdtest` CLI harness live (12144 checks, 2026-09-26). *Linux verification rig
      (2026-09-26, session 17): `tests/host` mock AE host drives every plugin's real
      EffectMain end-to-end (fxtest_<slug>: rects, unwritten pixels, GPU parity via OpenCL,
      ROI==crop, 8/16 vs 32f, HDR, half-res, cache honesty, transition endpoints), `--dump`
      PNG contact sheets, `tools/verify_linux.sh`.* Still to come: golden-image files for
      non-analytic effects
- [~] INF-06 Metal parity runner: `tests/metal_smoke.mm` compiles the exact embedded kernel
      source on the local device and checks GPU-vs-CPU parity (max err 3e-7 for blur).
      *2026-09-26: generalized on Linux — every effect's kernel runs through its real
      gpu.cpp on OpenCL/POCL (tests/host/gpu_opencl.cpp, value-ABI arg-count check) +
      `tools/metal_lint` type-checks every embedded Metal source without Apple tools.*
      Still to come: CI; a Metal backend for the mock host so the same fxtests run on Mac
- [~] INF-07 AEGL v0 done (2026-07-07): SmartFX lifecycle, PreRender rect math, point +
      neighborhood archetypes, float/popup/checkbox params, Metal device setup/dispatch.
      Still to come: bounds-growing/generator/two-input/time archetypes, angle/color/layer
      params, supervision hooks, Compute Cache wrapper (INF-15)
      *2026-09-27: aux layer params — up to two more layer params per effect (checkout ids
      40, 41; `CpuCtx/GpuCtx::aux`), never widening the result rect; Linux-rig verified.*
- [ ] INF-08 Windows build rig or CI (MSVC + CUDA 12.x + DXC): nothing Windows-side is "done"
      until this exists — **gates all DoD claims** (RISKS R2). CMake Win branch written
      (PiPLtool chain) but UNTESTED.
- [~] INF-09 Thread-safety analyzer. *macOS side done 2026-07-16: tools/run_thread_safety.sh
      (Adobe methodology, strict reviewed allowlist) — 13/13 binaries PASS; only mutable
      globals anywhere are the Hooks()/Desc() magic statics (attributed per-object).
      Remaining: run on every future commit (manual until CI exists); Windows-side scan
      with INF-08.*
- [~] INF-10 Arbitrary-data param support in AEGL (flatten/unflatten, sequence_data discipline)
      — needed by T5-07 multi-stop gradient, T2 flare designers
      *2026-10-05: first type `gradient_stops` (manifest `type = "gradient_stops"`; up to 16 RGBA
      stops): the full PF_Cmd_ARBITRARY_CALLBACK set (NEW / DISPOSE / COPY / FLAT_SIZE / FLATTEN /
      UNFLATTEN / INTERP / COMPARE / PRINT_SIZE / PRINT / SCAN) on an endian-safe, versioned,
      checksummed flat format (damaged data loads as the default), keyframable (interpolation
      defined in docs/ARCHITECTURE.md §4), decoded into `Recipe::stops`; no sequence_data needed
      (the param is AE-owned). Plus the first custom Effect Controls UI (PF_Cmd_EVENT, DrawBot;
      the editing model is host-agnostic and tested). Verified headlessly: mrdtest, the mock-host
      arbitrary-data protocol checks, the UI glue driven with synthetic events (tests/stops_ui_events);
      NOT verified: that AE accepts / draws / undoes it — in-host QA pending (QA_CHECKLIST.md,
      "Gradient stops"). Another arbitrary type (e.g. a curve / LUT editor) = a new codec + a
      `ParamType` + hooks beside `StopsHooks`.*
- [x] INF-11 RESOLVED 2026-07-07 (no work needed): per the user there is no 26.x SDK — the
      25.6 SDK is the current SDK for AE 2026. Re-open only if Adobe ships a newer SDK.
- [ ] INF-12 CUDA Driver-API/PTX migration spike (hardening; ARCHITECTURE §6) — post-Tier 1
- [ ] INF-13 Installer + codesign/notarization pipeline for ~296 binaries — before first release
- [ ] INF-14 Python binary-PiPL emitter — **only if** Rez fallback needed (ARCHITECTURE V4)
- [ ] INF-15 Compute Cache wrapper in AEGL (class registration, keying via param-state hashes)
      — first consumer is T2 glow LUTs or T4 texture tables

## Tier 0 — pipeline-proving slice (one per family; all archetypes + GPU + PiPL end-to-end)

- [~] T0-01 **MRD Gauss Blur** (`MRD_BlurGauss`, Blur & Focus) — separable gaussian/triangle/box;
      proves: neighborhood archetype, multi-pass GPU, param scaling at downsample.
      *2026-07-07: builds warning-clean on macOS arm64 (CPU 8/16/32 + Metal); .plugin bundle
      with verified PiPL; CPU checks pass; GPU-vs-CPU parity 3e-7 via metal_smoke.
      2026-07-08 in-host round 1: everything clean EXCEPT Repeat edges cropped to a hard
      rectangle → fixed (commits 81abf21 + da4b57e: I_EXPAND_BUFFER by archetype; Repeat
      redefined to spread-and-fade; Hold Frame mode added; v1.1).
      Retest round 2: Repeat fade was centered on the border (read like Transparent) →
      fixed 6a72f81 (coverage window: opaque to the border, fade only outside; v1.1.1).
      AWAITING RETEST. REMAINING for DoD: in-host QA re-pass, thread-safety analyzer run,
      Windows build + CUDA/DX kernels (INF-08).*
- [~] T0-02 **MRD Sharpen** (`MRD_Sharpen`, Blur & Focus) — unsharp mask on T0-01's kernels.
      *2026-07-15 (8e143b6): built CPU 8/16/32 + Metal via shared blur-pass kernel; parity
      3e-7; mrdtest coverage. Awaiting first in-host QA; analyzer + Windows pending.*
- [~] T0-03 **MRD Glow** (`MRD_Glow`, Light) — threshold + blur + screen/add; proves:
      bounds-growing archetype (VERIFY V3).
      *2026-07-15 (9723bfa): built CPU 8/16/32 + Metal (extract + shared blur ×2 + comp);
      parity 1.2e-7 on an expanded output rect. v1 is single-scale; blur pyramid + the
      linear-light toggle are v1.1 refinements. Awaiting first in-host QA — this is the
      real-world I_EXPAND_BUFFER probe. Analyzer + Windows pending.*
- [~] T0-04 **MRD Film Grain** (`MRD_FilmGrain`, Film) — proves: deterministic RNG CPU==GPU,
      GuidMixIn for time-seeded noise.
      *2026-07-15 (ed53fb8, aegl plumbing b4e1462): built CPU 8/16/32 + Metal; GPU parity
      BIT-EXACT at size 1; frame-stable ROI==crop pinned; animated grain keys the cache via
      time_varying/GuidMixIn. In-host round 1 found the missing I_MIX_GUID_DEPENDENCIES
      declaration → fixed 7315e64 (manifest-driven flag + load-time pairing guard),
      v1.0.1 AWAITING RETEST. Analyzer + Windows pending.*
- [~] T0-05 **MRD Vignette** (`MRD_Vignette`, Film) — radial falloff, point op.
      *2026-07-15 (707ca7a): built CPU 8/16/32 + Metal; first frame-relative effect (Recipe
      ref dims, ROI==crop pinned); parity 1.2e-7. Verify at half-res in-host (ref-dim DSF
      assumption). v1.1 (800a5c7): Roundness — circle blend / superellipse box, corners
      anchored, default 0 = v1.0 look. Analyzer + Windows pending.*
- [~] T0-06 **MRD Color Tune** (`MRD_ColorTune`, Color) — hue/sat/brightness/contrast point op.
      *2026-07-15 (808679b): built CPU 8/16/32 + Metal; Angle param type added to aegl/gen.py;
      parity ≤2.4e-7. Awaiting first in-host QA (check the Hue dial UI!); analyzer + Windows
      pending.*
- [~] T0-07 **MRD Mosaic** (`MRD_Mosaic`, Stylize) — proves block sampling.
      *2026-07-16 (b48b4bd): built CPU 8/16/32 + Metal; v1 = crisp center-sample cells,
      frame-anchored full-res grid (ROI==crop pinned); parity bit-exact. Tiering
      correction: averaged-cell mode (the "block average" above) needs a per-cell
      reduction pass — moved to a follow-up item. Analyzer + Windows pending.*
      *2026-09-27: the averaged-cell mode shipped as its own effect, MRD Mosaic Average (a
      per-cell reduction pass, one GPU thread per cell; same grid), leaving the Mac-verified
      MRD Mosaic untouched; Linux-rig verified.*
- [~] T0-08 **MRD Threshold** (`MRD_Threshold`, Color) — with invert toggle; proves clamp semantics at 32f.
      *2026-07-15 (ac4b5ab): built CPU 8/16/32 + Metal; first point-archetype effect (flag
      matrix exercised); hard-step parity bit-exact. Awaiting first in-host QA; analyzer +
      Windows pending.*
- [~] T0-09 **MRD Radial Gradient** (`MRD_GradientRadial`, Generate) — proves generator archetype.
      *2026-07-16 (11912b1; Point+Color param types e813163): built CPU 8/16/32 + Metal;
      parity 1.2e-7. QA PIN: Center crosshair must track 1:1 at full AND half res
      (Point-param unit assumption). Analyzer + Windows pending.*
- [~] T0-10 **MRD Drop Shadow** (`MRD_DropShadow`, Utility) — matte blur/offset/comp; second
      bounds-growing probe.
      *2026-07-15 (707ca7a): built CPU 8/16/32 + Metal; parity 1.8e-7 on expanded+offset
      geometry. v1 rounds offsets to whole pixels — sub-pixel (bilinear matte sampling) is a
      v1.1 item. Analyzer + Windows pending.*
- [~] T0-11 **MRD Edge Trace** (`MRD_EdgeTrace`, Stylize) — gradient-magnitude edges.
      *2026-07-16 (5f7561b): built CPU 8/16/32 + Metal; Sobel/Rec.709, three output modes;
      parity ≤2.4e-7. Analyzer + Windows pending.*
- [~] T0-12 **MRD Circle Wipe** (`MRD_WipeCircle`, Transitions) — proves two-input archetype +
      transition engine.
      *2026-07-16 (131acae): built CPU 8/16/32 + Metal; corner-normalized field; parity
      ≤3e-7. In-host QA (esp. two-layer sizes/PARs, endpoints), analyzer, Windows pending.*
- [~] T0-13 **MRD Dissolve** (`MRD_Dissolve`, Transitions) — engine base case; template for T8.
      *2026-07-16 (131acae): built; parity bit-exact incl. disconnected-B. Same pendings.*

**Tier 0 exit criteria**: all 13 at full DoD on macOS (CPU+Metal) and Windows (CPU+CUDA+DX once
INF-08 lands); rect archetypes verified in-host; only then scale breadth.

## Tier 1 — Blur / Focus (17)

- [~] T1-01 directional blur (angle + length, per-channel option) *(gather engine: MRD Directional Blur (Gaussian/triangle/box, per-channel lengths); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-02 per-channel blur (independent RGBA widths) *(per-channel separable engine: MRD Channel Blur (RGBA widths + Rel X/Y); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-03 chroma blur (luma/chroma separation, blur either) *(per-channel separable engine: MRD Chroma Blur (Rec.709 luma/chroma blur + scales); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-04 motion blur along curves/vector (param-driven; true motion vectors are T7 territory) *(gather engine: MRD Motion Blur — built per catalog BlurMotion: Start→End scale/rotation/offset path (zoom, spin, streak); BlurMoCurves' animated-curve variant needs param checkout at other times (T7); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-05 edge-aware smoothing blur (bilateral-style) *(gather engine: MRD Edge-Aware Blur (bilateral); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-06 soft focus (blur + original mix, highlight bloom) *(per-channel separable engine: MRD Soft Focus — premultiplied blur, mix, hue-preserving luma bloom; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-07 rack defocus (circle-of-confusion iris convolution, near/far) *(gather engine CoC op: MRD Rack Defocus — polygon/round iris, gamma-domain averaging, highlight boost; the catalog's RackDefocus is single-plane — near/far planes come with the Z variants T1-08; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-08 rack defocus, Z-buffer-driven (depth input layer) *(relief engine mode 15: MRD Z Defocus — iris bokeh by depth, CoC-gated gather; 2026-10-05: Depth Source popup (Depth Layer / Layer Brightness = the old behavior, default / Estimated from the video by the depth engine); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-09 Z-blur (depth-varying gaussian) *(relief engine mode 15: MRD Z Blur; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-10 Z-convolve (depth-varying kernel) *(relief engine mode 15: MRD Z Convolve — built-in kernel shapes; kernel-from-a-clip needs a third input; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-11 prism defocus (per-channel offset defocus / chromatic bokeh) *(gather engine CoC op: MRD Prism Defocus — per-channel ring bokeh, per catalog DefocusPrism; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-12 advanced lens defocus (iris shape/pointiness/rotation, CA, matte-box vignette) —
      biggest T1 item, its CoC engine feeds T1-07..11 *(the CoC engine is gather op 7 — MRD Lens Defocus: iris points/roundness/rotation, gamma + highlight boost, rim brightness, chromatic aberration, cat's-eye mechanical vignetting; reach <= 63 render px (O(r^2) gather — a separable/pyramid bokeh is the scale-up path); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-13 median filter (3x3..NxN, GPU histogram or sorting network) *(gather engine: MRD Median — exact per-channel median, GPU radix select on float keys, radius <= 15 render px; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-14 generic convolution (user matrix) *(gather engine: MRD Convolve (5x5 matrix + presets); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-15 convolution composite (kernel from second layer) *(new convolve engine: MRD Kernel Convolve; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-16 debanding (dither + selective smoothing) *(gather engine: MRD Deband (f3kdb-style references + edge mask + grain); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-17 grain removal (temporal-free v1: spatial luma/chroma denoise; temporal = T7 follow-up) *(relief engine mode 16: MRD Grain Removal — bilateral, luma/chroma amounts, edge mask; Linux-rig verified; Mac Metal compile + in-host QA pending)* *(temporal follow-up: time engine bilateral op — MRD Temporal Denoise; no motion compensation yet; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-18 edge blur (blur the layer along a matte's edges) *(ADDED 2026-09-28: catalog entry EdgeBlur had no backlog line; relief engine mode 15, zkind 5: MRD Edge Blur; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-19 rack defocus composite (foreground / middle / background, each defocused) *(ADDED 2026-09-28: catalog entry RackDfComp had no backlog line; Rack Defocus gather per layer + MrdRackComp: MRD Rack Defocus Comp; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-23 diffuse (scramble the pixels within an area, Blur Rel X / Y) *(ADDED 2026-10-04: catalog Diffuse had only the echo variant (T7-16) and the transitions; gather op 45: MRD Diffuse — square or disc area, Animate, Seed; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-24 convolve comp (front and back convolved with a kernel, composited by a matte) *(ADDED 2026-10-04: catalog ConvolveComp, which Kernel Convolve's note had left out; the convolve engine per layer at its own size + MrdRackComp: MRD Convolve Comp; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T1-25 depth estimation (a depth map from the video itself, for the Z effects' Depth layer) *(ADDED 2026-10-05: no catalog entry; new depth engine `mrd/depth.h` — classical multi-cue (ground prior, haze / detail / saturation / sharpness, exposure-matched motion parallax), temporal bilateral window, guided-filter upsampling: MRD Depth Estimate, and MRD Z Defocus Depth Source = Estimated; 2026-10-07: the Depth Source popup (Depth Layer / Layer Brightness / Estimated (Classic) / Estimated (AI)) on Z Blur / Z Glow / Z Fog / Z Fog Exp / Z Convolve (Z Comp: three items), MRD Depth Estimate Method (Classic / AI), and the Core ML Depth Anything V2 Small `DepthBackend` (model in a Models folder next to the plug-ins); follow-ups: Extend Depth Edges for Z Blur / Z Convolve; Mac Metal CPU-parity smoke and the Metal mock-host rig verified, in-host QA pending — see docs/DEPTH_ENGINE.md, docs/QA_CHECKLIST.md)*

## Tier 2 — Light / Glow / Lens (30)

- [~] T2-01 glow: aura variant (edge-hugging) *(glow engine: MRD Aura Glow — built per catalog GlowAura: palette-colored contour lines of the glow field; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-02 glow: darks variant (inverted-source glow) *(glow engine: MRD Dark Glow (smoky darkening, spreads past the layer); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-03 glow: distorted variant (noise-warped spread) *(TIERING CORRECTION 2026-09-26: the catalog's GlowDist is a DISTANCE glow (equal-brightness glow from threshold edges into the darker side), not a noise-distorted one — built per catalog as glow engine: MRD Distance Glow; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-04 glow: edge-only variant *(glow engine: MRD Edge Glow (Sobel edges + silhouette, own color); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-05 glow: noisy variant *(glow engine: MRD Noise Glow (sliding value-noise attenuation + jitter rate); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-06 glow: rainbow/spectral variant *(glow engine: MRD Rainbow Glow (hue by distance from threshold edges); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-07 glow: rings variant *(glow engine: MRD Ring Glow (per-channel difference-of-Gaussians rings, Width Rel X/Y); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-08 glow: high-quality multi-scale variant ("ultra"-class; own coined name) *(glow engine: MRD Layered Glow (up to 4 scales, spread + falloff, soft knee); Linux-rig verified; Mac Metal compile + in-host QA pending. Perf follow-up: very wide scales cost O(radius) per pixel — a downsampled pyramid for wide scales would make them cheap)*
- [~] T2-30 glow: orthicon (dark halo around highlights) *(NEW 2026-09-26 — catalog GlowOrthicon had no backlog line; glow engine: MRD Orthicon Glow; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-31 3D relight from a normal map (up to 4 lights) *(ADDED 2026-09-28: catalog entry Light3D had no backlog line; new light3d engine: MRD Light 3D; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-32 procedural Moon (phase, face, earthshine, glow, haze) *(ADDED 2026-09-28: catalog entry Luna had no backlog line; gather op 44: MRD Moon; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-33 night sky from a real star catalog *(ADDED 2026-10-04: catalog NightSky — the real stars (Yale Bright Star Catalogue to V 6.0, 5,080 stars) for a place and local date / time, through a perspective or fisheye camera; new `mrd/nightsky.h` engine: MRD Night Sky; the T2-28 Star Field stays the procedural generator; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-09 glow: Z-depth-aware variant *(glow engine depth slices: MRD Z Glow — 2..4 depth layers with near/far width and brightness; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-10 glare (comp of glints/rings/streaks on highlights) *(gather op 9: MRD Glare — star streaks + per-channel dispersed halo ring; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-11 glint (star streaks on highlights) *(gather op 9: MRD Glint — sub-pixel streak steps, taper; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-12 glint: rainbow variant *(gather op 9: MRD Rainbow Glint — hue by distance, Shift Out; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-13 light rays (radial volumetric-style rays from point) *(gather op 8: MRD Light Rays — per catalog Rays: beams from bright areas away from Center; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-14 edge rays (rays cast from edges) *(gather op 8: MRD Contour Rays — Sobel edges + silhouette; plus the catalog's optional Matte (Matte Type Scale / Color); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-15 laser beam (line generator w/ hot core + falloff) *(gather op 31: MRD Laser Beam — traveling bolt, repeat, perspective; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-16 lens flare (multi-element, designer params) *(gather op 15: MRD Lens Flare — glow + core, anamorphic streak, star rays, dispersed halo, seeded polygon ghosts along the center axis; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-17 lens flare: hotspot auto-track variant (brightest-point tracking; needs analysis pass + Compute Cache) *(new hotspot finder: one-thread GPU analysis pass -> 1x1 world read by a tracked gather kernel; no Compute Cache needed: MRD Hotspot Flare — up to four flares on separated spots (the catalog's "one or more"); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-18 adjustable "free lens" (element sandbox) *(new free-lens engine: MRD Flare Designer — six designed elements (glow / disc / ring / polygon / streak / star) along the light-pivot axis with size, softness, color, sides, rotation, dispersion; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-19 prism lens (spectral dispersion look) *(gather op 33: MRD Prism Lens — facet wedges, dispersion; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-20 hotspots *(2026-10-04 semantic fix: the scope catalog's hotspots effect keeps the areas above a threshold with their colors — color-op 23: MRD Hotspots (Extract / Stretch Contrast, Threshold, Softness, Boost); the earlier placed glows (gather op 17, up to 4) are now MRD Hotspot Glows; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-21 spotlight (cone light comp w/ falloff + ambience) *(gather op 16: MRD Spotlight — 1–2 3-D cone lights, incidence + distance falloff, ambient; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-22 3D-aware relight (normal-from-luma or Z input; v1 clearly scoped) *(relief engine mode 18: MRD Relight — 2 point lights, specular; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-23 bokeh lights generator *(gather op 19: MRD Bokeh Lights — jittered-grid discs / iris polygons, rim, twinkle, drift; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-24 caustics generator (animated refraction pattern; shares noise lib) *(gather op 23: MRD Caustics — magnification of a traveling-wave surface, analytic Hessian; uses hash lib, not value noise, so the curvature is smooth; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-25 light leaks generator *(gather op 21: MRD Light Leaks — edge-anchored wandering blobs, organic breakup, screen/add; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-26 flashbulbs (stochastic strobe pops; deterministic RNG) *(gather op 22: MRD Flashbulbs — time slots hashed on (seed, slot), decay, exposure pop; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-27 muzzle flash generator *(gather op 18: MRD Muzzle Flash — per-frame burst, flash probability; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-28 night sky / star field generator *(gather op 20: MRD Star Field — two star layers, temperature, twinkle, nebula, over layer or sky; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T2-29 aurora generator (spline-guided curtain light) *(gather op 32: MRD Aurora — 4-point Catmull-Rom curtain, folded rays; Linux-rig verified; Mac Metal compile + in-host QA pending)*

## Tier 3 — Distort / Warp (37)

- [~] T3-01 generic distort (noise-field warp) *(relief engine lens mode: MRD Distort — Lens layer gradient warp per the catalog, Lens Source Noise = evolving noise field; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-02 distort: blur composite variant *(relief engine lens blur: MRD Distort Blur; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-03 distort: chroma variant (per-channel field offsets) *(relief engine chroma mode: MRD Distort Chroma — Cb/Cr offsets, luma fixed; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-04 distort: RGB-split variant *(relief engine per-channel lens: MRD Distort RGB; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-05 bubble warp (lens-array look, variant A) *(f5c82c0 MRD Bubble Warp; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-06 bubble warp variant B (animated boil) *(f5c82c0 MRD Bubble Warp 2; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-07 chroma warp (radial spectral smear) *(f5c82c0 MRD Chroma Warp; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-08 corner-pin warp (4-point, inverse bilinear/homography) *(f5c82c0 MRD Corner Pin; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-09 water-drop ripple warp *(warp map MapDrops: MRD Water Drops — up to 6 placed centers; Centers From: Centers Layer puts them on a Centers layer's bright spots (the hotspot finder, strength from brightness above Center Threshold); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-10 fisheye (barrel/pincushion, FOV model) *(889a468 MRD Fisheye; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-11 magnify (local zoom lens) *(889a468 MRD Magnify; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-12 perspective warp (homography from angles) *(f5c82c0 MRD Perspective; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-13 polar warp (rect↔polar both directions) *(889a468 MRD Polar Warp; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-14 puddle (concentric ripples) *(889a468 MRD Puddle; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-15 puff (local swell/pinch) *(f5c82c0 MRD Puff; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-16 repeat/tile warp (grid replication + edge behavior) *(built per the catalog's WarpRepeat — N transforms From → To, averaged — on gather op 2: MRD Warp Repeat; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-17 transform warp (scale/rot/translate w/ wrap modes + motion-blur samples) *(889a468 MRD Transform Warp; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-18 vortex (swirl around center) *(889a468 MRD Vortex; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-19 wave warp A (directional sine stack) *(889a468 MRD Waves; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-20 wave warp B (crossed/radial waves) *(889a468 MRD Waves 2; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-21 hyper push/pull zoom (zoom-burst warp) *(gather op 2: MRD Hyper Zoom; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-22 infinite zoom (recursive self-sample; bounded iterations) *(gather op 24: MRD Infinite Zoom — Droste copies, seamless phase, spin; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-23 pixel-mosh (datamosh-style displacement smear) *(gather op 41, stateless: MRD Datamosh; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-24 pixel-sort (scanline luminance sorting; GPU = per-line sort network) *(gather op 37 — chunked runs sorted by exact rank per pixel instead of a sort network: MRD Pixel Sort; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-25 tile scramble (grid shuffle, seeded) *(f5c82c0 MRD Tile Scramble; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-26 edge stretch (border extension art) *(f5c82c0 MRD Edge Stretch; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-27 distort-emboss (height-field relief warp) *(TIERING NOTE 2026-09-26: the catalog's only match is EmbossDistort, built as T4-12 MRD Emboss Distort — covered there, no separate plugin)*
- [~] T3-28 warped mirror (funhouse reflect) *(warp map MapMirror: MRD Warped Mirror — rippled reflection across an axis; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-29 kaleidoscope: triangle *(14577b0 MRD Kaleido Triangles; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-30 kaleidoscope: square *(14577b0 MRD Kaleido Squares; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-31 kaleidoscope: diamond *(14577b0 MRD Kaleido Diamonds; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-32 kaleidoscope: octagon *(14577b0 MRD Kaleido Octagons; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-33 kaleidoscope: polar *(14577b0 MRD Kaleido Polar; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-34 kaleidoscope: radial *(14577b0 MRD Kaleido Radial; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-35 fly's-eye tiling: rect cells *(14577b0 MRD Fly's Eye Rect; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-36 fly's-eye tiling: hex cells *(14577b0 MRD Fly's Eye Hex; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T3-37 fly's-eye tiling: circle cells *(14577b0 MRD Fly's Eye Circles; Linux-rig verified; Mac Metal compile + in-host QA pending)*

*(T3-29..37 are one mirror/tiling core + 9 manifests — build the core once.)*

## Tier 4 — Stylize / Paint / Texture (50)

- [~] T4-01 cartoon (bilateral quantize + edge lines) *(relief & screen engine mode 9: MRD Cartoon — separable bilateral smoothing, soft posterize, gradient outlines; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-02 cartoon: painterly variant *(gather op 38: MRD Cartoon Paint; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-03 auto-paint (stroke synthesis from image gradients) *(gather op 38: MRD Auto Paint; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-04 chalk brush look *(gather op 38: MRD Chalk; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-05 oil brush look *(gather op 38: MRD Oil Paint; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-06 sketch (pencil hatch from luma/gradients) *(mode 8: MRD Sketch — gradient outlines + two jittered hatch sets; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-07 etching (engraved-line look) *(mode 8: MRD Etching — two engraved line sets by tone; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-08 crosshatch *(mode 8: MRD Crosshatch — four tone bands of hand-drawn strokes; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-09 emboss (relief) *(relief engine mode 1: MRD Emboss — Bumps layer, smooth, light direction/elevation, gray-relief output; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-10 emboss: glass variant *(relief engine mode 4: MRD Emboss Glass — lens offset with prismatic dispersion + specular; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-11 emboss: shiny/specular variant *(relief engine mode 2: MRD Emboss Shiny — Blinn-Phong above the flat level; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-12 emboss: distort variant *(relief engine mode 3: MRD Emboss Distort — relief as a lens; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-13 halftone (dot screen, luma) *(relief & screen engine mode 5: MRD Halftone — Euclidean dots, layer-anchored screen, smooth source; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-14 halftone: CMYK/color variant *(mode 6: MRD Halftone Color — CMY / CMYK / RGB dots; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-15 halftone: concentric-rings variant *(mode 7: MRD Halftone Rings — duotone ring line screen; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-16 posterize (levels + dither option) *(color-op engine batch: MRD Posterize; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-17 solarize *(color-op engine batch: MRD Solarize; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-18 pseudocolor (false-color LUT curves) *(color-op engine batch: MRD Pseudo Color; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-19 nearest-color quantize (palette snap) *(TIERING CORRECTION 2026-09-26: the catalog's NearestColor is a TEMPORAL collector — keeps, per pixel, the color closest to a Match Color across consecutive frames (clean plates from moving foregrounds). Needs T7-01 frame history; moved behind it.)* *(time engine nearest op: MRD Nearest Color — the temporal collector; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-20 two-tone map *(color-op engine batch: MRD Duotone; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-21 three-tone map *(color-op engine batch: MRD Tritone; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-22 four-tone map *(color-op engine batch: MRD Quadtone; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-23 monochrome (channel-weighted B/W) *(color-op engine batch: MRD Monochrome; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-24 broadcast-safe preview (illegal-range highlight; pairs w/ T5-05) *(color-op engine batch: MRD Gamut Warning; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-25 stone-tile mosaic (irregular tesserae + grout) *(gather op 39: MRD Stone Tiles; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-26 grid overlay generator *(texture engine batch 2: MRD Grid (3D-rotatable line grid, coverage composite); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-27 procedural shape generator (SDF shapes, stroke/fill) *(texture engine batch 2: MRD Shape (star/flower/polygon SDF, swirl, fill or outline); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-28 texture: cellular *(texture engine: MRD Cells; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-29 texture: chroma spiral *(texture engine batch 2: MRD Chroma Spiral; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-30 texture: flux (flowing FBM) *(texture engine: MRD Flux Texture; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-31 texture: folded (domain-warped bands) *(texture engine: MRD Folded Texture; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-32 texture: seamless loop noise *(texture engine batch 2: MRD Loops — built per catalog TextureLoops: three sets of overlapping rings; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-33 texture: micro-detail (high-freq surface) *(texture engine: MRD Micro Texture; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-34 texture: moiré interference *(texture engine batch 2: MRD Moire; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-35 texture: dendrite/branching ("neuron"-class; own name) *(texture engine: MRD Neuron Texture; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-36 texture: noise emboss *(texture engine: MRD Noise Emboss; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-37 texture: noise paint *(texture engine batch 2: MRD Noise Paint; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-38 texture: plasma *(texture engine batch 2: MRD Plasma; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-39 texture: ridged fractal *(texture engine: MRD Ridges; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-40 texture: spots/dots field *(texture engine: MRD Spots; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-41 texture: tiles *(texture engine batch 2: MRD Tiles (hex / triangle / diamond / star); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-42 texture: weave *(texture engine batch 2: MRD Weave; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-43 clouds: base FBM *(texture engine: MRD Clouds; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-44 clouds: color-smoothed *(texture engine: MRD Color Clouds; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-45 clouds: multi-color *(texture engine: MRD Tinted Clouds; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-46 clouds: perspective plane *(texture engine: MRD Perspective Clouds; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-47 clouds: warped/psychedelic (own name) *(texture engine: MRD Psychedelic Clouds; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-48 clouds: vortex *(texture engine: MRD Vortex Clouds; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-49 psychedelic blob generator *(texture engine batch 2: MRD Acid Blobs; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T4-50 psychedelic stripe generator *(texture engine batch 2: MRD Acid Stripes; Linux-rig verified; Mac Metal compile + in-host QA pending)*

*(T4-28..50: one noise/FBM + palette engine, 23 manifests. T2 generators reuse it.)*

## Tier 5 — Color / Grading / Utility (14)

- [~] T5-01 gamma (per-channel) *(color-op engine batch: MRD Gamma; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T5-02 invert (channel-selectable; simple standalone) *(color-op engine batch: MRD Invert; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T5-03 chroma clamp / broadcast-safe enforce *(color-op engine batch: MRD Chroma Clamp; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T5-04 color fuse (catalog ColorFuse: up to three stylized LUT looks, host / LUT colorspace) *(2026-09-29: re-pointed from a two-layer blend (duplicating MRD Layer Blend, T9-09) to the catalog's meaning — new look engine `mrd/looks.h`: 16 built-in looks (grade rows standing in for LUTs) in a LUT space via `mrd/colorspace.h`: MRD Look Blend v2; LUT files / image-layer LUTs need INF-10 or full-res layer checkouts; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T5-05 tint (black/white point remap + preserve luma) *(color-op engine batch: MRD Tint; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T5-06 gradient: linear *(color-op engine batch: MRD Linear Gradient; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T5-07 gradient: multi-stop (needs INF-10 arbitrary data) *(gather op 42 with six fixed stop params — no arbitrary data needed: MRD Gradient Ramp; Linux-rig verified; Mac Metal compile + in-host QA pending. 2026-10-05: **MRD Gradient Stops** — up to 16 keyframable RGBA stops edited on a gradient bar in the Effect Controls window (INF-10 arbitrary-data param + custom UI), linear / radial / angular / reflected / diamond, repeat / mirror, dither; a NEW effect, Gradient Ramp untouched; CPU + Metal parity-tested on this Mac, mock-host rig green; in-host QA of the UI pending)*
- [~] T5-08 math ops (add/mul/screen/etc. against constant or layer) *(blend engine math kind: MRD Math Ops; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T5-09 matte ops (grow/shrink/blur/invert mattes) *(relief engine mode 13: MRD Matte Tools; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T5-10 matte ops composite variant (apply via second layer) *(relief engine mode 13: MRD Set Matte — alpha or luma of a matte layer; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T5-11 Z-comp (depth-based two-layer composite) *(new zcomp engine + AEGL aux layer params (Layer B, Depth A, Depth B): MRD Z Comp; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T5-12 channel switcher/remapper *(color-op engine batch: MRD Channel Shuffle; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T5-13 color-transform passthrough (matrix/LUT apply; true OCIO = research, see RISKS R9) *(color-op engine batch: MRD Color Matrix — 3x4 matrix; built-in OCIO-standard spaces: T5-17; LUT apply still out; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T5-14 beauty / skin smoothing (edge-aware smooth + skin matte) *(relief engine mode 17: MRD Beauty — internal skin matte, plus the catalog's optional Matte layer and Skin Detection toggle (the matte mixes the result in); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T5-15 dog vision (dichromatic yellow/blue view) *(ADDED 2026-09-26: catalog entry DogVision had no backlog line; color-op engine (matrix op): MRD Dog Vision; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T5-16 multi-point gradient *(ADDED 2026-09-28: catalog entry GradientMulti had no backlog line; gather op 43: MRD Gradient Multi — up to six colored points, inverse-distance blend, blend modes; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T5-17 color space transform *(ADDED 2026-09-29: catalog OCIOTransform; new `mrd/colorspace.h` (28 built-in spaces: camera logs, ACES, display curves, XYZ; gamut matrices with Bradford / CAT02 adaptation; constants cross-checked against OCIO's builtins) as color-op 22: MRD Color Space — no external OCIO config (RISKS R9); Linux-rig verified; Mac Metal compile + in-host QA pending)*

*(HSB, threshold, radial gradient deduped into T0-06/08/09.)*

## Tier 6 — Film & Restoration (28)

- [~] T6-01 grain: static variant (non-temporal) *(color-op 21: MRD Static Grain — per render pixel, per catalog GrainStatic; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-02 grain: high-fidelity multi-layer variant ("ultra"-class; own name) *(gather op 36: MRD Sensor Grain; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-03 film damage (scratches/hairs/flicker/jitter combo) *(gather op 10: MRD Film Damage — dust, hairs, wandering scratches, stains, flicker, shake; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-04 film look (grade + grain + softness + vignette combo) *(gather op 35: MRD Film Look; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-05 film roll/sprocket edge simulation *(gather op 28: MRD Film Strip — sprockets, roll with frame lines, gate weave; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-06 film burn (in-clip burn-through; dissolve variant lives in T8-47) *(gather op 30: MRD Film Burn — built per the catalog's FilmBurn: edge light bleed, sprockets, specks, grain; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-07 bleach bypass grade *(color-op engine batch: MRD Bleach Bypass; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-08 VHS damage (tracking, head-switch, chroma bleed) *(gather op 11: MRD VHS Damage; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-09 TV damage / channel-change glitch *(gather op 12: MRD TV Damage — roll, sync wobble, RGB split, bars, snow, scanlines; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-10 digital/compression damage (macroblocking, dropout) *(gather op 13: MRD Digital Damage — per catalog DigitalDamage minus freeze-frames (need frame history, T7); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-11 JPEG-artifact simulation (DCT quantize) *(gather op 14: MRD JPEG Damage — per catalog JpegDamage: quality, frequency-band scales, decode errors, block scale; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-12 dust overlay (seeded particles) *(gather op 27: MRD Dust — pseudo-3D drifting specks and hairs; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-13 grunge texture overlay *(gather op 29: MRD Grunge — stains, grime, flecks, scratches; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-14 scanlines *(color-op engine batch: MRD Scanlines; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-15 scanlines: mono/CRT variant *(color-op engine batch: MRD Scanlines Mono; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-16 vintage 2-strip color process *(color-op engine batch: MRD Two-Strip Color; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-17 vintage 3-strip color process *(color-op engine batch: MRD Three-Strip Color; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-18 flicker generator *(color-op matrix with per-frame gains: MRD Flicker — random / wave / both, color flicker; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-19 flicker: match-to-reference-layer variant *(time engine deflicker path: MRD Flicker Match, with the optional Matte; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-20 flicker: match color/matte variant *(time engine deflicker path, per channel: MRD Flicker Match Color, plus the catalog's optional Matte (measures only its area; current-frame matte); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-21 flicker removal (global luma) — needs frame history (coordinate w/ T7 machinery) *(T7-01 frames + cell-mean grids: MRD Deflicker — global at Cell Size 100%, local below; optional Matte; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-22 flicker removal: color/matte variant *(per channel: MRD Deflicker Color, plus the catalog's optional Matte (measures only its area; each frame through its own matte); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-23 interlaced-field removal (adaptive deinterlace v1) *(gather op 40: MRD Field Remove — comb-adaptive, single-frame; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-24 frame repair (spatial infill v1; temporal v2 w/ T7) *(temporal first, since T7-01 landed: MRD Frame Repair fills a damage matte from neighbouring frames, or — Mode Replace Frames — rebuilds a run of whole frames from the good frames around it, motion compensated (`mrd/flow.h`); spatial infill: MRD Infill — push-pull pyramid fill of a hole matte or transparent areas; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-25 zebra over/under-exposure indicator *(color-op engine batch: MRD Zebra Tone — TIERING CORRECTION: the catalog's Zebrafy is a luma-sinusoid banding stylize, not an exposure indicator; built per the catalog; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-26 zebra: color-channel variant *(color-op engine batch: MRD Zebra Tone Color — per-channel variant, same correction; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-27 Z-fog: linear falloff *(relief engine mode 14: MRD Z Fog — Depth layer; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T6-28 Z-fog: exponential falloff *(relief engine mode 14: MRD Z Fog Exponential; Linux-rig verified; Mac Metal compile + in-host QA pending)*

*(Base grain + vignette deduped into T0-04/05.)*

## Tier 7 — Time / Motion (17) — R&D-flagged, see RISKS R4

- [~] T7-01 time machinery in AEGL: multi-frame checkout, frame ring-buffer, WIDE_TIME — *(multi-frame checkout + FrameSet + time engine; Linux-rig verified via mock-host time frames; in-host WIDE_TIME caching QA pending; no ring buffer — AE's own frame cache serves repeated checkouts)* —
      **prerequisite for all of T7 + T6-21..24**
- [~] T7-02 retiming (frame-blend v1; optical-flow retime is explicitly out of v1) *(time engine: MRD Retime; **v2: Motion Compensated** — block-matching motion field `mrd/flow.h`, frames slid along the motion instead of cross-faded; no true dense optical flow; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T7-03 time average (N-frame accumulate) *(time engine: MRD Time Average; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T7-04 time displacement (per-pixel time offset from matte) *(time engine, map selector: MRD Time Displacement; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T7-05 time slice (per-line/region time offsets) *(time engine, row selector: MRD Time Slice; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T7-06 per-channel time warp *(time engine: MRD Channel Time; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T7-07 shake generator (procedural camera shake, deterministic) *(warp engine transform: MRD Shake — smooth value-noise motion of time, Hide Edges; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T7-08 stabilization v1 (block-matching global motion; labeled v1, no optical-flow claims) *(new stabilize engine on the T7-01 frames: MRD Stabilize — integer SAD search + integer Lucas-Kanade sub-pixel, path smoothing; v2 Motion: Position, Rotation & Scale — a small rotation + scale fit from the four grid quarters' matches, trusted smoothly (texture, noise, lever arm, residual); Linux-rig verified; Mac Metal compile + in-host QA pending; 2026-10-07: Motion Source Live / Analyzed with an Analyze / Reset Analysis button pair, the analysis stored as a hidden arbitrary-data param (multi-stride measurement + one robust least-squares solve, honest weak count, per-frame signature gate), see docs/QA_CHECKLIST.md "Stabilize: Analyze" for what only After Effects can confirm)*
- [~] T7-09 motion detection (frame-difference matte) *(time engine diff op: MRD Motion Detect; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T7-10 freeze frame *(time engine: MRD Freeze Frame — Mode Every N Frames (the catalog's FreezeFrame: hold each group of N frames, 1 1 1 1 1 6 6 6 6 6 11; 2026-10-04 semantic fix) or At Frame (hold from / until a frame); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T7-11 single-frame grab (hold from time X); also the catalog's GetFrame *(time engine: MRD Frame Grab — Grab Frame animates, so keyframing it retimes the clip arbitrarily: the catalog's "Get Frame"; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T7-12 frame jitter (random hold/repeat, seeded) *(time engine: MRD Frame Jitter; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T7-13 random-edit glitching (seeded cut shuffle) *(time engine: MRD Edit Glitch — seeded jump cuts, plus the catalog's RandomEdits as Mode Shuffle Whole Clip (every piece once, repeatable; new Recipe.total_frames); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T7-14 clip reversal / edit reversal *(time engine: MRD Reverse — a frame range, plus the catalog's ReverseEdits (Mode Each Edit) and ReverseClip (Mode Whole Clip); Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T7-15 trail/echo (decay stack) *(time engine: MRD Echo; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T7-16 diffuse trail variant (noise-spread echoes) *(time engine, affine taps: MRD Diffuse Echo; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T7-17 feedback loop *(time engine, compounding affine echoes: MRD Feedback — stateless, so a frame-echo approximation of true output feedback; Linux-rig verified; Mac Metal compile + in-host QA pending)* (bubble / distort sub-variants as modes, not separate plugins — tiering correction: brief listed 3, one plugin with a popup is cleaner) *(DONE 2026-10-05: Distortion popup None / Bubble (the catalog's FeedbackBubble: each echo swelled k + 1 times about Center) / Lens (FeedbackDistort: each echo displaced along the Lens Layer's luma gradient, k + 1 times); time engine TimeFrame lens / bub; Linux-rig verified; Mac Metal compile + in-host QA pending)*

## Tier 8 — Transitions (60) — thin wrappers on INF-04 engine + core renderers

Wipes (one field function each; T0-12 circle done first) — **ALL DONE on macOS**
(mac-verified per-shape parity smokes; full DoD still gated on in-host QA + Windows):
- [x] T8-12 line *(7aff07a — first breadth wipe, the per-shape template; parity ≤2.4e-7)* ·
- [x] T8-03 rectangle · T8-01 clock · T8-11 rings · T8-08 stripes *(batch 1 `1eb0fcd` + scaffolding)* ·
- [x] T8-02 checker · T8-10 dots · T8-17 diffuse/noise · T8-05 wedge *(batch 2 `711b826`)* ·
- [x] T8-04 star · T8-06 double wedge · T8-07 four wedge · T8-09 tiles · T8-15 pointillize *(batch 3 `e995876`)* ·
- [x] T8-13 plasma · T8-19 flux · T8-20 cloud · T8-21 blob *(batch 4 `2e57677`, one FBM core on the INF-03 expansion `e6f8b2e`)* ·
- [x] T8-14 moiré · T8-16 cellular · T8-18 weave · T8-22 bubble *(batch 5 `a352c83` — organic roster complete)*

Dissolve-through-X (each = envelope-driven core renderer inside the cross-dissolve;
pattern + `two_input_neighborhood` archetype landed with T8-30):
- [x] T8-30 through blur *(b0601a6 — pattern-prover; MrdThroughMix + ThroughEnvelope)* ·
- [x] T8-40 through glow *(2fe9cd5 — multi-stage core + intensity-0 exact-endpoint fast path)* ·
- [~] T8-31 through defocus *(through-X + gather op 7: MRD Through Defocus; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-32 through diffuse-scatter *(5ce4218 MRD Diffuse Dissolve; Linux-rig verified; Mac Metal compile + in-host QA pending)* ·
- [~] T8-33 through digital damage *(through-X + gather op 13: MRD Through Digital Damage; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-34 through distort *(generic through-X on the warp engine's FBM displacement: MRD Through Distort; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-35 through edge rays *(through-X + edge rays: MRD Through Contour Rays; Linux-rig verified; Mac Metal compile + in-host QA pending)* ·
- [~] T8-36 through film look *(through-X + gather op 35: MRD Through Film Look; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-37 through flashbulbs *(through-X + gather op 22: MRD Through Flashbulbs; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-38 through glare *(through-X + glare: MRD Through Glare; Linux-rig verified; Mac Metal compile + in-host QA pending)* ·
- [~] T8-39 through glint *(through-X + glint, streak length rides the envelope: MRD Through Glint — Tint or Rainbow colors (the catalog's DissolveGlintRainbow); Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-41 through hi-fi glow *(through-X + layered glow engine: MRD Through Hi-Fi Glow; Linux-rig verified; Mac Metal compile + in-host QA pending)* ·
- [~] T8-42 through lens flare *(through-X + gather op 15: MRD Through Lens Flare — the light sweeps start → end; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-43 through light leak *(through-X + gather op 21: MRD Through Light Leak; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-44 luma-ordered *(5ce4218 MRD Luma Dissolve; Linux-rig verified; Mac Metal compile + in-host QA pending)* ·
- [~] T8-45 through pixel-mosh *(through-X + gather op 41: MRD Through Datamosh; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-46 through pixel-sort *(through-X + gather op 37: MRD Through Pixel Sort; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-47 through film burn *(through-X + gather op 30: MRD Through Film Burn; Linux-rig verified; Mac Metal compile + in-host QA pending)* ·
- [~] T8-48 through puddle *(through-X + puddle warp: MRD Through Puddle; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-49 through rays *(through-X + light rays: MRD Through Rays; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-50 through shake *(through-X + transform warp, hashed jolts: MRD Through Shake; Linux-rig verified; Mac Metal compile + in-host QA pending)* ·
- [~] T8-51 through speckle static *(5ce4218 MRD Static Dissolve; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-52 through tiles *(5ce4218 MRD Tile Scatter; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-53 through vortex *(through-X + vortex warp: MRD Through Vortex; Linux-rig verified; Mac Metal compile + in-host QA pending)* ·
- [~] T8-54 through waves *(through-X + waves warp: MRD Through Waves; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-55 through energy-zap *(through-X + gather op 34: MRD Through Energy Zap — bolts grow Source → Target, then drain; Linux-rig verified; Mac Metal compile + in-host QA pending)*

Motion transitions & utilities:
- [~] T8-60 card flip *(motion engine: MRD Card Flip; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-61 strip slide *(motion engine strips over a Background layer: MRD Strip Slide; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-62 strip slide: transition variant *(motion engine: MRD Strip Slide Transition; Linux-rig verified; Mac Metal compile + in-host QA pending)* ·
- [~] T8-63 3D swish-pan *(motion engine: MRD Tumble 3D; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-64 pan swish *(motion engine: MRD Swish Pan; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-65 whip pan (own easing; no AI cutout) *(motion engine: MRD Whip Pan — Whip easing, RGB split; Linux-rig verified; Mac Metal compile + in-host QA pending)* ·
- [~] T8-66 cut-to-dissolve utility *(time engine: MRD Cut To Dissolve; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-67 energy zap: from *(new zap-fan engine: MRD Lightning From Edges — bolts out of a From Object's edges along their normals; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-68 energy zap: to *(zap-fan engine: MRD Lightning To Edges — a fork from Source Point to a To Object's edges; Linux-rig verified; Mac Metal compile + in-host QA pending)* ·
- [~] T8-69 energy zap: hi-fi *(gather op 34: MRD Energy Zap — line or spline path, bolts, branches, wiggle, loop travel; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-70 parallax strips *(motion engine mode 3: MRD Parallax Strips; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T8-71 parallax strips: transition variant *(motion engine mode 3: MRD Parallax Strips Transition; Linux-rig verified; Mac Metal compile + in-host QA pending)* ·
- [~] T8-72 flutter cut *(motion engine whole-frame choices: MRD Flutter Cut; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [x] T8-73 generic transition utility base *(CLOSED 2026-10-04, by design: the catalog's generic "Transition" entry is a transition builder that chains other effects of that suite and loads presets — it hosts other plugins, which an After Effects effect cannot do. The shared transition machinery (INF-04 engine + the Through-X wrappers) is this suite's equivalent)*
- [~] T8-74 TV channel change *(ADDED 2026-09-28: catalog entry TVChannelChange had no backlog line; through-X on the TV damage op + a picture fade, cut at the midpoint: MRD Channel Surf; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T8-75 film roll (roll one clip off vertically, the next on, with film damage) *(ADDED 2026-09-28: catalog entry FilmRoll had no backlog line; roll compose + gather op 10: MRD Film Roll; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T8-76 film dissolve (gamma-domain crossfade) *(ADDED 2026-09-28: catalog entry DissolveFilm had no backlog line; MrdFilmDissolve: MRD Film Dissolve; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T8-77 through auto-paint *(ADDED 2026-09-28: catalog entry DissolveAutoPaint had no backlog line; through-X + gather op 38: MRD Through Auto Paint; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T8-78 through bubble *(ADDED 2026-09-28: catalog entry DissolveBubble had no backlog line; through-X + bubble warp: MRD Through Bubble; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T8-79 hyper push *(ADDED 2026-10-04: catalog HyperPush is a transition (a push toward the viewer that turns into a dissolve; T3-21 Hyper Zoom is the single-layer burst); through-X on gather op 2 with one zoom path across the transition (outgoing 1 -> 2^Zoom Range, incoming 2^-Zoom Range -> 1), Burst, Spin, Shake: MRD Zoom Push; the catalog's "bonus color" is not built; Linux-rig verified; Mac Metal compile + in-host QA pending)*
- [~] T8-80 hyper pull *(ADDED 2026-10-04: catalog HyperPull; the same engine moving away from the camera: MRD Zoom Pull; Linux-rig verified; Mac Metal compile + in-host QA pending)*

## Tier 9 — Sweep-up (9)

- [~] T9-01 double edges *(relief engine mode 12: MRD Double Edges; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T9-02 directional edges *(relief engine mode 12: MRD Directional Edges; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T9-03 edge flash *(glow engine flash mode: MRD Edge Flash — Front / Back glows crossing the edges, Front over Back; Linux-rig verified; Mac Metal compile + in-host QA pending)* ·
- [~] T9-04 edge colorize *(relief engine mode 12: MRD Edge Colorize; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T9-05 band-pass filter *(glow engine signed composite 8: MRD Band Pass; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T9-06 streak generator *(gather op 25: MRD Streaks; Linux-rig verified; Mac Metal compile + in-host QA pending)* ·
- [~] T9-07 sparkle generator *(gather op 26: MRD Sparkles — Bright Areas, plus the catalog's optional Matte (each sparkle weighted at its center); Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T9-08 sparkle: color variant *(gather op 26: MRD Sparkles Color, with the same optional Matte; Linux-rig verified; Mac Metal compile + in-host QA pending)* · - [~] T9-09 layer-comp utility *(blend engine: MRD Layer; Linux-rig verified; Mac Metal compile + in-host QA pending)*

---

## Known GPU differences

The mock-host rig (`-DMRD_METAL_RIG=ON`, `ctest -L metalrig`; tests/host/fxtest_main.cpp) passes 285 of 297
plug-ins (2026-11-30). In the other 12, GPU-against-CPU parity fails in a few of the randomized settings (1 to 3
of 400 to 1200 checks each, at full or half resolution); every other check passes. Each is a correctness item
(the GPU kernel must match its CPU reference, or a tolerance needs a stated reason in its manifest):

| Effect | Slug | What differs |
| --- | --- | --- |
| MRD Perspective Clouds | `clouds_perspective` | GPU vs CPU, one random set |
| MRD Look Blend | `color_fuse` | GPU vs CPU at half resolution, one set |
| MRD Color Space | `color_space` | GPU vs CPU, full and half resolution |
| MRD Convolve Comp | `convolve_comp` | GPU vs CPU, full and half resolution |
| MRD Emboss Glass | `emboss_glass` | GPU vs CPU, full and half resolution |
| MRD Rainbow Glint | `glint_rainbow` | GPU vs CPU, full and half resolution |
| MRD Motion Detect | `motion_detect` | GPU vs CPU, one set |
| MRD Through Distort | `through_distort` | GPU vs CPU, full and half resolution |
| MRD Through Energy Zap | `through_energy_zap` | GPU vs CPU at half resolution |
| MRD Corner Pin | `warp_corner_pin` | GPU vs CPU, full and half resolution |
| MRD Perspective | `warp_perspective` | GPU vs CPU, full and half resolution |
| MRD Lightning To Edges | `zap_to` | GPU vs CPU, full and half resolution |

Follow-up (no user impact): some internal identifiers still carry the old names replaced on 2026-11-30 (effect
folders / slugs such as `psyko_blobs`, `luna`, `free_lens`; engine names such as `mrd/freelens.h`, `kTexPsyko*`,
`kGatherPixelMosh`). Only display names and match names are frozen at release; these can be renamed any time.

---

## Tiering corrections applied vs. the brief

1. Duplicates removed: mosaic, vignette, HSB, base grain, radial gradient appear once (Tier 0)
   not twice.
2. Transition engine reclassified from "Tier 4" to core infrastructure (INF-04), proven in T0.
3. Feedback bubble/distort variants merged into one plugin with a mode popup (T7-17).
4. T7-01 added: shared multi-frame machinery is its own work item the brief implied but didn't list;
   T6 flicker-removal/frame-repair depend on it.
5. Film-burn transition moved from T6 into T8 (T8-47) where all dissolve variants live.
6. "Advanced lens defocus" (T1-12) is scheduled as the *engine* for the whole defocus family —
   build it before polishing T1-07..11 variants.
7. Sapphire's generic **Effect** entry (the Effect Builder: chains other Sapphire effects and loads presets) is CLOSED by
   design (2026-11-06, Sapphire parity audit), like its Transition Builder (T8-73): it hosts other plug-ins, which an After
   Effects effect cannot do. After Effects' own effect stack and animation presets are the equivalent.
