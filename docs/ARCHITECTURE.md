# Meridian — Architecture

**Meridian** is an original, professional-grade VFX plugin suite for Adobe After Effects:
native C++ `.aex` effects, SmartFX/32-bit float throughout, MFR-safe, GPU-accelerated with
mandatory CPU fallbacks. Functional scope target: ~270–300 effects across Blur/Focus, Distort,
Light, Stylize, Generate, Color, Film, Time, Transitions, and Utility.

The code, algorithms and descriptions in this suite are original. A list of an established
commercial suite's effects (296 entries; private research, not part of the public repository)
was used as a functional scope catalog: "the suite needs a defocus with iris-shape control,"
never as a source of code or descriptive text. Many effects share that list's plain
visual-effects terms (Glow, Lens Flare, Vignette); the names it had coined were replaced before
the first public release (CHANGELOG 2026-11-30).

- Suite display name: **Meridian** (working name — trivially changeable, see §1)
- Match-name prefix: **`MRD_`** (frozen at first public release; see §1)
- Status: awaiting go-ahead. No effect code written yet.

---

## 1. Identity and branding as build data

All branding lives in one file, `suite.toml` (repo root), consumed by the code generator
(TOML, not YAML: Python ≥3.11 parses it with zero dependencies via `tomllib`):

```toml
[suite]
name = "Meridian"        # display prefix: "MRD Gauss Blur", categories "Meridian Blur & Focus"
prefix = "MRD"           # match names: "MRD_BlurGauss" — frozen since the first public release
vendor = "Meridian"
category_prefix = "Meridian"
support_url_base = "https://github.com/awpri/Meridian/blob/main/docs/effects.md#"   # + slug: the catalog entry
copyright = "© 2026 awpri and Meridian contributors. Apache License 2.0"           # also each bundle's Info.plist
```

The macOS bundle identifier of each plug-in is `MRD_BUNDLE_ID_PREFIX` (a CMake cache variable, default
`io.github.awpri.meridian`) plus its match name without the prefix: `io.github.awpri.meridian.Moon` for `MRD_Moon`. A
fork that distributes its own builds sets its own prefix.

Rules:
- **Display names, category names, vendor, URL**: renameable at any time before release; a
  rename is one edit + regenerate.
- **Match names (`MRD_*`)**: written into users' project files by AE. Frozen forever at first
  public release. Renaming display names later is fine; renaming match names breaks projects.
- Category scheme (10 user-facing categories in Effects & Presets): `Meridian Blur & Focus`,
  `Meridian Distort`, `Meridian Light`, `Meridian Stylize`, `Meridian Generate`,
  `Meridian Color`, `Meridian Film`, `Meridian Time`, `Meridian Transitions`,
  `Meridian Utility`.
- Naming originality rule: generic graphics terms (blur, glow, vortex, kaleidoscope) are fair
  game; coined/distinctive commercial names are not. Before finalizing any display name, check
  it against the scope catalog's names (avoid verbatim distinctive names) and
  against AE's built-in effect names (the `MRD` prefix already disambiguates, but avoid
  confusion anyway). Trademark screen on suite + effect names before first release (RISKS R8).

---

## 2. Verified platform facts (ground truth on disk)

Everything below was read directly from the After Effects SDK (25.6, its `Examples/` tree;
downloaded from Adobe, not part of this repository), not recalled from memory. File references
are to that tree. **The local SDK is 25.6 (spec version 13.29)**, while the
product target is AE 2026 (26.x) — see §12 for what that means.

| Fact | Source |
|---|---|
| `PF_OutFlag2_SUPPORTS_SMART_RENDER` = `1L<<10` | `Headers/AE_Effect.h:992` |
| `PF_OutFlag2_FLOAT_COLOR_AWARE` = `1L<<12` (may require SMART_RENDER) | `AE_Effect.h:994` |
| `PF_OutFlag2_AUTOMATIC_WIDE_TIME_INPUT` = `1L<<17` | `AE_Effect.h:999` |
| `PF_OutFlag2_SUPPORTS_GPU_RENDER_F32` = `1L<<25`; set at GLOBAL_SETUP **and** GPU_DEVICE_SETUP; must also set `PF_RenderOutputFlag_GPU_RENDER_POSSIBLE` (=0x2) at pre-render | `AE_Effect.h:1007,2506` |
| `PF_OutFlag2_SUPPORTS_THREADED_RENDERING` = `1L<<27` | `AE_Effect.h:1009` |
| `PF_OutFlag2_MUTABLE_RENDER_SEQUENCE_DATA_SLOWER` = `1L<<28` | `AE_Effect.h:1010` |
| `PF_OutFlag2_SUPPORTS_DIRECTX_RENDERING` = `1L<<29` (requires GPU_RENDER_F32) | `AE_Effect.h:1011` |
| GPU frameworks: `PF_GPU_Framework_NONE/OPENCL/METAL/CUDA/DIRECTX` — **there is no Metal-specific out flag**; Metal rides `SUPPORTS_GPU_RENDER_F32` + the framework enum. Only DirectX has an extra flag. | `AE_Effect.h:2476–2482` |
| GPU render is a **separate command selector**: `PF_Cmd_SMART_RENDER_GPU`, plus `PF_Cmd_GPU_DEVICE_SETUP/SETDOWN` | sample `SDK_Invert_ProcAmp.cpp:1186–1203` |
| `GuidMixInPtr` callback on PreRender for extra cache-key inputs | `AE_Effect.h:2549` |
| Pixel ranges: 8bpc 0–255, **16bpc 0–32768** (not 65535), 32bpc float (HDR, unclamped) | `AE_Effect.h:568–570` |
| SDK spec version 13.29 ("Support URL field + new entry point") | `AE_EffectVers.h:13–14` |
| Modern registration: export **both** `EffectMain` and `PluginDataEntryFunction2` (registers name/match/category/entry/support-URL at scan time via `PF_REGISTER_EFFECT_EXT2`) | `Util/entry.h`, sample `:1139–1160` |
| PiPL properties in current use: `Kind {AEEffect}`, `Name`, `Category`, `CodeMacIntel64`/`CodeMacARM64`/`CodeWin64X86`/`CodeWinARM64`, `AE_PiPL_Version {2,0}`, `AE_Effect_Spec_Version {PF_PLUG_IN_VERSION, PF_PLUG_IN_SUBVERS}`, `AE_Effect_Version` (packed literal), `AE_Effect_Info_Flags`, `AE_Effect_Global_OutFlags`/`_2` (hex literals that must equal GlobalSetup), `AE_Effect_Match_Name`, `AE_Reserved_Info`, `AE_Effect_Support_URL` | `SDK_Invert_ProcAmpPiPL.r` |
| Sample PiPL hex check: `0x2a001400` = SMART_RENDER \| FLOAT_COLOR_AWARE \| GPU_RENDER_F32 \| THREADED \| DIRECTX — decoded and confirmed against the flag bits | same file `:53–55` |
| `PF_GPUDeviceSuite1`: `GetDeviceInfo`, `Acquire/ReleaseExclusiveDeviceAccess`, `Allocate/Free/PurgeDeviceMemory`, **`CreateGPUWorld`/`DisposeGPUWorld`** (GPU intermediates for multi-pass), `GetGPUWorldData` | `Headers/AE_EffectGPUSuites.h:77–214` |
| Compute Cache API: `kAEGPComputeCacheSuite` v1 (frozen AE 18.2); callbacks `generate_key` / `compute` / `approx_size_value` / `delete_compute_value`; key must hash **all** inputs (use `PF_ParamUtilsSuite::PF_GetCurrentState` for layer-param hashes) | `Headers/AE_ComputeCacheSuite.h` |
| Single-source GPU kernels: Boost.Preprocessor macro system (`GF_KERNEL_FUNCTION`) expands one kernel file to CUDA/OpenCL/Metal/HLSL | `GPUUtils/PrGPU/KernelSupport/KernelWrapper.h` etc. |
| Windows GPU build: `nvcc -arch=sm_50 -use_fast_math -m64 -c` → obj, links `cudart_static.lib`; HLSL via `ParseHLSL.py` + `dxc -T cs_6_5 -enable-16bit-types` → `.cso`/`.rs` assets loaded from disk at DEVICE_SETUP; OpenCL/Metal via clang/cl preprocess → `CreateCString.py` → embedded source string compiled at DEVICE_SETUP. Env vars: `CUDA_SDK_BASE_PATH`, `BOOST_BASE_PATH`, `DXC_SDK_BASE_PATH`. | sample `.vcxproj:364–416`, Mac `project.pbxproj:27–30` |
| PiPL build: Mac = Rez build phase on the `.r`; Win = preprocess `.r` + `PiPLtool.exe` (ships in `Examples/Resources/`) | `project.pbxproj:173–182`, `Resources/PiPLtool.exe` |
| Docs (fetched 2026-07-07): AE 25.4 pairs with **CUDA 12.8**; docs recommend the CUDA **Driver API** for forward driver compatibility, with statically-linked runtime (`cudart_static`) as the sanctioned alternative — which is what the SDK sample actually does | ae-plugins.docsforadobe.dev/intro/gpu-build-instructions/ |

---

## 3. Binary and packaging model

**One effect per `.aex`/`.plugin`, per Adobe's recommendation.** At ~296 effects that is ~296
binaries. Consequences, accepted deliberately:

- **Shared code is a static library** (`mrd_core` + `mrd_aegl`), linked into every plugin. v0
  stays static: zero loader/rpath/version-skew risk, each binary self-contained. If total
  installed size becomes a problem at scale (hundreds of MB), the escape hatch is a shared
  dynamic core installed alongside the plugins — that's a build-system change, not an
  architecture change, because nothing in the code assumes static linkage.
- **Startup scan cost**: AE scans every plugin at launch. Mitigations: `PluginDataEntryFunction2`
  makes scan-time registration cheap (no GLOBAL_SETUP at scan); do nothing heavy in
  GLOBAL_SETUP; never touch the GPU outside GPU_DEVICE_SETUP/render.
- **Signing/notarization**: ~296 bundles to codesign per platform, one notarized installer on
  macOS. A release-automation problem, not an architecture problem (RISKS R5).
- Mac: `.plugin` bundle, **arm64 native** (x86_64 optional later, additive). Win: `.aex` DLL,
  x64. (`CodeWinARM64` exists in the PiPL spec — parked as a future target, not in scope.)
- AE-only for v0. No `'PrMr'` branches, no legacy `PF_Cmd_RENDER` path. Core math stays
  host-agnostic (§5) so a Premiere port later is contained in the glue layer.

---

## 4. Host integration layer — `mrd_aegl`

The only code in the repo that includes AE headers. One implementation of the SmartFX
lifecycle, written once, tested once, reused ~296 times.

**Lifecycle handled by AEGL (effects never see raw selectors):**

```
PluginDataEntryFunction2  → generated registration (name/match/category/URL from manifest)
PF_Cmd_ABOUT              → generated from manifest
PF_Cmd_GLOBAL_SETUP       → version + out_flags/out_flags2 from generated flag constants
PF_Cmd_PARAMS_SETUP       → generated from manifest param table
PF_Cmd_GPU_DEVICE_SETUP   → per-framework kernel compile/load; re-assert GPU out_flags2
PF_Cmd_SMART_PRE_RENDER   → archetype-driven checkout + rect math + GPU_RENDER_POSSIBLE + GuidMixIn (an effect declaring I_MIX_GUID_DEPENDENCIES calls it in EVERY pre-render: the time when its hook says the output depends on time, zeros otherwise)
PF_Cmd_SMART_RENDER       → checkout pixels → CPU dispatch → checkin
PF_Cmd_SMART_RENDER_GPU   → same, GPU dispatch
PF_Cmd_SEQUENCE_*         → default no-op (policy below)
PF_Cmd_ARBITRARY_CALLBACK → only effects with a gradient_stops param (arb_stops.cpp, "Arbitrary-data params" below) or an analysis_data param (analysis.cpp, "Analysis" below), routed by the param's id
PF_Cmd_EVENT              → the gradient_stops effects: the Effect Controls window UI (stops_ui.cpp, DrawBot)
PF_Cmd_USER_CHANGED_PARAM → effects with an Analyze button only (analysis.cpp): the button press
PF_Cmd_UPDATE_PARAMS_UI   → the same effects: the status line (cosmetic; never an error to the host)
```

**Render archetypes.** Every effect declares one; AEGL owns the pre-render rect math for it.
This is where `result_rect`/`max_result_rect` correctness is enforced *by shared code*:

1. **PointOp** — per-pixel function of input. Checkout = request; `result_rect` = input result ∩
   request; `max_result_rect` = input max.
2. **NeighborhoodOp(pad)** — convolution/sampling with finite support (blur, sharpen, median,
   edge). Checkout = request expanded by `pad`; result = request; max = input max expanded by
   pad. **Rule: `pad` may depend on params at the current time, never on the request itself.**
3. **BoundsGrowingOp(pad)** — output legitimately exceeds input bounds (glow, drop shadow).
   Like NeighborhoodOp but result = (input result expanded) handled against the request. Tier 0
   includes glow + drop shadow precisely to prove this archetype in-host (see VERIFY V3).
4. **Generator** — output independent of input pixels (gradients, textures, clouds, star
   fields), optionally composited over source. Result = request; max = layer/comp bounds.
5. **TwoInput** — transitions and matte utilities: second layer via `PF_ADD_LAYER` param,
   checked out alongside the source.
   *Aux layers (2026-09-27):* up to `kMaxAuxLayers` (2) further layer params after the first
   (mattes, depth maps) are checked out with the same padded request and time under ids
   `kAuxCheckoutId + k` (40, 41), recorded in `Recipe::aux_rect` / `has_aux`, and handed to
   the render as `CpuCtx::aux[k]` / `GpuCtx::aux[k]` with `aux_origin_x/y` (null when
   disconnected). Unlike the first layer param they never widen the result rect. The mock
   host serves them from `RenderSpec::aux` (fxtest: depth-map-like fields, connected in two
   of three sets). First user: T5-11 Z Comp (B + Depth A + Depth B).
6. **TimeOp** — checks out the source at other times (echo, retime; Tier 7). Uses
   `PF_OutFlag2_AUTOMATIC_WIDE_TIME_INPUT`; per-frame checkouts happen in pre-render.
   *Layer params per frame (2026-09-28):* a TimeOp can also take layer params at the frame
   offsets (a moving matte): the manifest's `time_layers = ["param_id", ...]` becomes
   `EffectDesc::time_layers`, a bitmask of layer slots (0 = the first layer param, 1 + i = aux
   layer i). Slot j at frame k is checked out with the same request under id
   `kTimeLayerCheckoutId + j x kMaxTimeFrames + k` (64..), recorded in
   `Recipe::frame_layer_rect`, and handed over in `FrameSet::layer[j][k]` with
   `layer_origin_x/y` (null when empty at that time). The mock host shifts layer params in
   time like the input. First user: Deflicker / Deflicker Color's Matte.
   *Implemented (T7-01, 2026-09-27):* the effect's `TimeHooks::frames` hook returns up to
   `kMaxTimeFrames` (16) frame offsets from the params at the current time (never from the
   request); PreRender checks the input out at each (`current_time + offset × time_step`,
   checkout ids 2..) with the same padded request, and the result rect is the union over all
   frames (other frames may show pixels where the current one has none). SmartRender hands
   the worlds to the render as `CpuCtx::frames` / `GpuCtx::frames` (`FrameSet`: world,
   origin, offset per frame; null world = transparent). Effects whose offsets depend on the
   absolute frame (freeze, grab) also declare `time_varying` so the cache key includes the
   time. Linux rig: the mock host serves the input d frames away as the current frame shifted
   (2d, d) px with wrap-around and dimmed 3%/frame — deterministic motion + flicker.

**MFR / thread-safety policy (mandatory, enforced by review + analyzer):**
- Every effect ships with `PF_OutFlag2_SUPPORTS_THREADED_RENDERING`, truthfully.
- No mutable statics/globals anywhere in `mrd_core`/`mrd_aegl`/effects. Allowed: `const`/
  `constexpr` tables, `thread_local` scratch, immutable-after-GLOBAL_SETUP data.
- Render never writes `sequence_data`. Policy: effects don't use sequence_data at all. (An
  arbitrary-data param does NOT need it — it is a param, so AE owns its storage, undo, keyframes
  and copy / paste; the Effect Controls UI keeps its transient state in the window context,
  below.) We do not set `MUTABLE_RENDER_SEQUENCE_DATA_SLOWER`.
- Per-frame parameters travel PreRender → Render exclusively via `pre_render_data` (a POD
  "recipe" struct owned by AEGL, freed by `delete_pre_render_data_func`) — the sample's pattern.
- Expensive shared precomputes (big LUTs, sorted kernels, spline tables) go through the
  **Compute Cache suite**, keyed by a hash of every contributing input, never through ad-hoc
  caches.
- Anything the render depends on beyond params + checked-out layers (e.g. layer time feeding a
  noise seed) is mixed into the cache key via `GuidMixInPtr` in pre-render.
- CI gate: Adobe's `ae-plugin-thread-safety` analyzer runs on every binary (RISKS R6), plus a
  repo lint that greps effect/core code for non-const namespace-scope state.
- **Intra-frame threading: none in v0.** MFR already parallelizes across frames; competing with
  it wastes cores. Pointwise CPU ops may use the host iterate suites (host-pool-aware, the
  sample's approach); neighborhood ops run straight single-threaded loops. Revisit only with
  profiling evidence.

**Resolution independence (every spatial param, no exceptions):** AEGL converts user-unit
params to render units through one helper that applies `downsample_x/y` and pixel aspect
ratio, so half/quarter-res previews are correct suite-wide by construction. This is a classic
whole-suite bug class; it gets one chokepoint.

**Arbitrary-data params and a custom Effect Controls UI (INF-10, first user: MRD Gradient
Stops).** Manifest: `type = "gradient_stops"`, `default = [[pos, r, g, b, a], ...]` (2..16 stops,
every value 0..1), optional `ui_height` (px, 48..400, default 72); at most two per effect.
`tools/gen.py` sets `PF_OutFlag_CUSTOM_UI` (out_flags bit 15) in both the PiPL and `kOutFlags`
(GLOBAL_SETUP refuses an effect that has the param but not the flag) and the registration passes
`&aegl::kStopsHooks` — every other effect passes null, so none of this is linked into them.
- *Param:* `PF_ADD_ARBITRARY2(..., PF_PUI_CONTROL, ...)` + `register_ui(PF_CustomEFlag_EFFECT)`:
  the Effect Controls window sends the param's control area `PF_Cmd_EVENT`s; the stopwatch /
  keyframes stay AE's. The value handle holds one `mrd::GradStops` (fixed 324 bytes, native
  byte order, never leaves the process). All callbacks (`aegl/src/arb_stops.cpp`) are stateless
  and thread-safe (AE calls INTERP on render threads at checkout) and never trust a handle
  (null / too small / unlockable reads as the default set; everything is re-normalized).
- *Data model and codecs* (`core/include/mrd/gradstops.h`, host-agnostic, unit-tested): 1..16
  stops (position + straight RGBA, each 0..1), kept sorted (stable: equal positions are a hard
  edge); the editor never goes below 2. **Flat format v1** (project file): little-endian,
  written byte by byte, `"MGST"`, u16 version, u16 header bytes (16), u16 count, u16 stop-record
  bytes (20), CRC-32 of header bytes 0..11 + the records, then n x 5 IEEE-754 binary32. A reader
  uses the stored header / stride, so a later version may widen either; more than 16 stops are
  clamped to the first 16. UNFLATTEN of truncated / corrupt / foreign data never fails the load:
  the param's own default set is substituted. PRINT / SCAN: one tab-separated line
  `MRDGradientStops<TAB>n<TAB>pos r g b a ...` (locale-independent), SCAN refuses anything else
  with `PF_Err_CANNOT_PARSE_KEYFRAME_TEXT`; COMPARE orders by count, then stop by stop.
- *Keyframe interpolation (INTERP, t in 0..1):* equal counts: stop i of A blends with stop i of B
  (position and RGBA, so keyframes match stops by ORDER, not identity); different counts: the
  result has max(nA, nB) stops, each stop of the shorter set claims the nearest stop of the longer
  one strictly in order, and every unclaimed stop of the longer set blends with the shorter set's
  own colour at that position (a stop that exists in only one keyframe fades in as a stop ON the
  other's curve instead of popping); the result is re-sorted. t = 0 / 1 reproduce the keyframes,
  t outside 0..1 or NaN is clamped. Alpha blends premultiplied at render time (`GradPremul`), so
  a fade to a transparent stop never drags a dark colour in.
- *Render:* PreRender's `BuildRecipe` checks the param out and copies its set into
  `Recipe::stops[k]` (decoded, normalized, 1..16 stops); Render never touches the host's handle.
  A checked-out param is part of AE's cache key like any other (an in-host QA item, not something
  a test can see).
- *UI:* `PF_Cmd_EVENT` -> `StopsHooks::event` (`aegl/src/stops_ui.cpp`; the Linux rig links
  `stops_ui_stub.cpp`, whose mock host never sends events): `NEW_CONTEXT`, `DRAW` (DrawBot: a
  bar of 2 px colour slices over a checkerboard where not opaque, pentagon markers, a swatch and a
  label), `DO_CLICK` + `DRAG` (`send_drag` / `continue_refcon` carry the dragged stop),
  `KEYDOWN` (Delete / Backspace), `ADJUST_CURSOR`. What a click / drag / key does to a stop set is
  `core/include/mrd/gradbar.h` (no AE, no drawing; unit-tested): click the bar adds a stop with
  the gradient's colour there, drag moves it (re-sorts past neighbours, selection follows), drag
  off the control and release (or Option/Alt-click, or Delete) removes it, never fewer than 2 or
  more than 16; double click a marker or click the swatch opens `PF_AppColorPickerDialog`, AE's
  own colour picker, for that stop (alpha is kept). An edit changes the live value handle in
  place and sets `PF_ChangeFlag_CHANGED_VALUE` (the SDK's way to make a custom-UI edit an
  undoable / redoable value change that keyframes when the stopwatch is on). The selection and the
  drag preview are NOT part of the value: they live in `PF_Context::plugin_state`, so selecting
  never creates an undo step or a keyframe.

---

## 5. Render core — `mrd_core` (host-agnostic)

Static library, zero AE includes, fully unit-testable from the CLI (§9). C++17.

- **Image model**: `ImageView<T>` (non-owning: data, w, h, rowbytes) over `Pixel8/Pixel16/PixelF`.
  Kernels are written once in float math; per-depth load/store traits do the conversion
  (8: /255; 16: /32768 — **not** 65535; 32: passthrough). HDR rule: float pixels may exceed
  [0,1] and go negative; kernels must not clamp except where semantically required
  (threshold, broadcast-safe), and clamping happens at 8/16 store only.
- **Sampling**: clamp/repeat/mirror/transparent edge policies; bilinear + bicubic (Catmull-Rom);
  one `Remap` utility (`dest(x,y) = sample(src, warpField(x,y))`) that feeds the entire
  Distort/Kaleidoscope/Transition-shape family.
- **Convolution**: separable 1D passes (Gaussian/triangle/box from one radius parameterization,
  IIR/recursive Gaussian later for huge radii), generic 2D kernels, morphology (min/max) for
  edge/shadow work.
- **Noise/hash**: deterministic integer-hash RNG (PCG-family) and value/gradient/simplex-style
  noise + FBM built on it. **Determinism rule: identical hash-based results on CPU and every
  GPU backend** — no `rand()`, no trig-hack noise, no platform-varying transcendentals in the
  noise path. This is what makes grain/textures verifiable CPU-vs-GPU and stable across renders.
- **Color**: RGB↔HSV/HSL, luma (Rec.709 default, documented), sRGB↔linear helpers, 3×3 matrix
  ops. Policy v0: process in the layer's working space as delivered by AE; effects that benefit
  from linear-light math (glow, defocus, dissolve) expose a documented "Process Linear" toggle
  using the helpers. Deeper OCIO/color-managed-project integration is a VERIFY item (V6).
- **Transition engine**: see §7.
- **Family engines** (2026-09 — the breadth strategy): one per-pixel (or per-pass) CPU
  function + a statement-for-statement device mirror + ONE shared kernel body per family,
  so a new effect is a manifest + a decode that packs its UI into the engine's parameter
  vector. Each has an `aegl/<engine>_effect.h` for decode helpers, CPU run and GPU dispatch.
  | Engine | Core / device mirror | Shape |
  |---|---|---|
  | Warp (INF-02) | `mrd/warp.h`, `warps.h` / `mrd_warp_device.h` | inverse map + premultiplied bilinear, edges, 2×2 AA |
  | Color-op | `mrd/colorops.h` / `mrd_colorops_device.h` | op code + p[16]/i[4]/salt per pixel; op 22 = built-in color spaces (`mrd/colorspace.h` / `mrd_colorspace_device.h`: per-channel transfer curves on the device, the gamut + white-adaptation matrix composed in double on the host) |
  | Texture | `mrd/texture.h` / `mrd_texture_device.h` | kind switch + evolving noise, colorize, composite, coverage |
  | Gather filter | `mrd/gather.h` / `mrd_gather_device.h` | op code + p[32]: neighborhood gathers (median, convolve, bilateral, ...) |
  | Per-channel blur | `mrd/chanblur.h` / `mrd_chanblur_device.h` | separable H/V with per-slot widths + pre/post transforms |
  | Glow family | `mrd/glowfx.h` / `mrd_glowfx_device.h` | extract → ≤4 signed separable scales → composite (glows clamp G ≥ 0; band-pass keeps it signed); optional depth slices (each scale blurs its depth layer's share of the extract — Z glow); flash mode (Front / Back extracts in two accumulators, mixed by the Front's alpha, composited over Front-over-Back — edge flash) |
  | Relief & screen | `mrd/relief.h` / `mrd_relief_device.h` | smoothed premultiplied plane of the Bumps layer or source (bd-px border) → relief modes (normal from central differences of its luma → Lambert / specular, optional lens-offset reads) or screen modes (layer-anchored halftone cells reading the plane at their centers, rings, tone-ranged line screens with hand-drawn strokes and outlines, cartoon posterize + outlines) or lens modes (refraction along the plane's slope: per-channel, chroma-only, blur along the tilt) or edge modes (double, directional, colorized) or matte (levels on the plane's alpha/luma), depth-fog and depth-blur (CoC-gated Vogel-disk gather) modes, denoise / beauty (YCbCr blends of the bilateral plane) and relight (point lights); the plane may be an evolving noise field instead of a layer; optional separable bilateral smoothing; never grows the layer |
  | Night sky | `mrd/nightsky.h` / `mrd_nightsky_device.h` (+ generated `mrd_stars_table.h`) | the real stars (Yale Bright Star Catalogue to V 6.0, 5,080 stars, packed two words each in a `GF_CONSTANT` table with a declination-band / RA-cell index, brightest first per cell): the host composes Julian day -> sidereal time -> IAU 1976 precession -> local East / North / Up -> camera into one 3x3 (double); per pixel the device finds the sky cells within the brightest star's reach and sums windowed Gaussians of the stars there (airmass extinction, twinkle, blackbody color; exactly 0 beyond a star's window, so ROI renders match bit-for-bit); no scratch worlds |
  | Looks | `mrd/looks.h` / `mrd_looks_device.h` (+ `mrd_looks_table.h`) | up to three built-in looks (one row of grade parameters each — mono, saturation, split tone, lift / gain, gamma, S-curve — in a table shared by CPU and device via `GF_CONSTANT`) on display-referred values clamped to [0, 1], inside a LUT space reached from the host space with `mrd/colorspace.h` |
  | Two-layer blend | `mrd/blend.h` / `mrd_blend_device.h` | this layer + a layer param (or a constant): W3C compositing with 27 blend modes (separable, HSL, add/subtract/divide/average), per-input darks/lights/saturation, or color-only math ops |
  | Motion transitions | `mrd/motion.h` / `mrd_motion_device.h` | A and B as cards (their layer rects) under per-side inverse homographies (2-D moves, 3-D card moves under a pinhole camera) keyed across the shutter — stratified, per-pixel-jittered motion-blur taps; or strips sliding along their length with eased, staggered per-strip offsets; or three depth layers of drifting glass strips (shift along, lens bend across, edge rim); analytic one-pixel card coverage; card-over / dissolve / sum composites, optional RGB split; exact endpoint copies and whole-frame cut / flash / invert choices |
  | Kernel convolution | `mrd/convolve.h` / `mrd_convolve_device.h` | this layer convolved with an n × n kernel resampled from a kernel layer's whole frame (luma / alpha weights; disc fallback) — weights once per render (CPU) / a prep pass into a scratch world (GPU), then premultiplied sums with a highlight-boost exponent |
  | Time engine | `mrd/timeops.h` / `mrd_time_device.h` | TimeOps: the current frame and up to 16 frames at other times folded left to right (sum / screen / max / behind / luma-diff / nearest-to-color / bilateral-in-time), per-frame per-channel weights, optional per-frame affine taps (+ a repeated bubble warp and a map-luma-gradient lens displacement on those taps, for MRD Feedback) and per-pixel hat weights from a selector (map luma or row); GPU = Init + one Step pass per frame (ping-pong accumulators, ≤4 worlds per dispatch) + Final; deflicker path: layer-anchored cell-mean grids (one small pass per image) → bilinear gain field |
  | Motion field | `mrd/flow.h` / `mrd_flow_device.h` | block-matching "optical flow lite" between two whole frames (global pad), in layer coordinates: 8-bit premult luma, 4 × 4 coarse pyramid + exhaustive search of each half-block-grown block, ±3 px fine search about 4 × the coarse vector and about 0, int64 structure-tensor validity (aperture problem), 3 × 3 / 7 × 7 median fill, bilinear per-pixel field → a 32f plane (red = vx, green = vy); all integer but the last step, so devices agree exactly; GPU = Down + Coarse + Refine + Smooth + Field (one thread per coarse pixel / block / block / block / dst pixel); consumed by the time engine as `TimeArgs::lens_on = 2` (Retime, Frame Repair Replace Frames) |
  | Depth estimation | `mrd/depth.h` (+ `mrd/depth_gpu.h`, the host-independent dispatch plan) / `mrd_depth_device.h`, `mrd_depth_kernels.h` | TimeOp (whole frames via a global pad): relative near-ness from the picture alone — a ~480-cell working grid (cell = ceil(long side / 480), layer-anchored), per-cell color + luma statistics, a temporal bilateral average over up to 7 frames, monocular cues (haze, detail, saturation, sharpness) vs their row medians, a ground-plane prior from an auto / manual horizon, motion parallax from `mrd/flow.h` on the working-grid frames (exposure-matched, global motion removed, coherence- and zoom/roll-gated, block-averaged, off in the sky), robust fusion, then a wide separable guided filter and a full-resolution apply so depth edges follow image edges; `DepthBackend` is the seam for a trained network; flow / histograms / percentiles exact on every device, float stages to ulps; GPU = 19 kernels in one command stream over grid-sized scratch worlds. Consumers: MRD Depth Estimate, MRD Z Defocus (Depth Source = Estimated). See [DEPTH_ENGINE.md](DEPTH_ENGINE.md) |
  | Stabilization | `mrd/stabilize.h` / `mrd_stab_device.h` | TimeOp (whole frames via a global pad): per neighbor frame an integer SAD search of 8-bit luma on an inset point grid (one GPU thread per candidate offset; exact on every device) + an integer Lucas-Kanade sub-pixel step on 3×3-averaged luma (one thread) → a 1-row motion world; v2 also matches the grid's four quarters (their SAD tables in the S world's channels, summing exactly to the whole grid's) and fits a small rotation + scale from their deviations, texture-weighted and smoothly trusted; a one-thread fit pass folds the motion world into the path (shift + turn, 1×1 world); the current frame resampled onto the weighted mean path |
  | Depth composite | `mrd/zcomp.h` / `mrd_zcomp_device.h` | this layer + layer B, each with a depth map (aux layers): per pixel the nearer in front (step or smoothstep of the depth difference), mixing the two premultiplied over orders; GPU = matte pass (depth maps → w) + composite pass (≤4 worlds each) |
  | Hotspot finder | `mrd/hotspot.h` / `mrd_hotspot_device.h` | analysis pass for light- and spot-tracking effects (Hotspot Flare's lights, Water Drops' Centers layer; up to 6 separated spots brightest first): box-averaged luma on a layer-anchored grid, first maximum in scan order, weighted centroid around it; GPU = one thread → a 1×1 world that a tracked gather kernel (`MrdGatherTracked`) reads for its light position (global pad: ROI-independent) |
  | Zap fan | `mrd/zapfan.h` / `mrd_zapfan_device.h` (+ `mrd/zap.h`) | lightning to / from an object layer's edges: an analysis pass (one GPU thread per bolt) picks a hashed-random qualifying edge point (box-averaged alpha / luma, disjoint-window differences) + outward normal → a 1-row world; the pixels draw Energy Zap's `ZapSeg` bolts (shared bolt primitives in `mrd/zap.h`) |
  | Free lens | `mrd/freelens.h` / `mrd_freelens_device.h` | a flare designed element by element: six analytic shapes (glow, disc, ring, polygon, streak, star) on the light→pivot axis, per-channel sizes for dispersion, light over the layer; one pointwise kernel (its own 83-word values struct) |
  | Spatial infill | `mrd/infill.h` / `mrd_infill_device.h` | push-pull pyramid over the whole layer (global pad): level 0 = premultiplied color × keep weight + the weight, ceil-halved averages up, then F_L = C_L + (1 − W_L) × bilinear(F_L+1) down; one pass per level (≤4 worlds each), the last straight into dst |
  | Averaged-cell mosaic | `mrd/cellavg.h` / `mrd_cellavg_device.h` | MRD Mosaic's full-res-anchored grid with each cell's premultiplied mean: one GPU thread per cell sums its render pixels (geometric count, off-source pixels transparent) into a cells world, then a lookup pass |
  | Normal-map relight | `mrd/light3d.h` / `mrd_light3d_device.h` | the layer as albedo, a normal-map layer (n = 2 rgb − 1, Y up or down) as the surface; up to four point lights: Lambert diffuse + Blinn specular with optional distance falloff, + ambient; one pointwise kernel |
  | Through-X | `aegl/through_effect.h` + `mrd_through_mix.h` | any engine on A and B at envelope strength → exact-endpoint mix |
  Rules: expression ORDER identical in both mirrors (parity is ulp-level); full-res
  frame-anchored coordinates for anything positional (half-res previews match); ROI
  renders bit-identical to full-frame crops (continuous taps split integer/fraction
  relative to the pixel, never absolute checkout coordinates).
- Style: warning-clean at high warning levels on clang + MSVC (CI-enforced), no exceptions
  across the AE boundary (AEGL catches everything — the sample's `try/catch` pattern).

---

## 6. GPU architecture

**Analysis (an "Analyze" button; first user: MRD Stabilize).** Manifest: `analysis = true`, exactly one `analysis_data` param (hidden),
one or more action `button` params and exactly one `status = true` button; the effect's `analysis.cpp` supplies
`const aegl::AnalysisHooks& Analysis()` (`aegl/include/aegl/aegl.h`), the registration passes it (every other effect passes null).
`gen.py` sets `SEND_UPDATE_PARAMS_UI` (the status line) and `I_MIX_GUID_DEPENDENCIES` (the analysis the frame renders from is mixed into the
cache key). The design answers an independent review of the first prototype (which kept 320 KB in sequence_data):
- *Where the result lives:* ONE flat byte blob as the value of the hidden arbitrary-data param (`PF_ParamFlag_CANNOT_TIME_VARY`,
  `PF_PUI_NO_ECW_UI | PF_PUI_INVISIBLE`; NEW / DISPOSE / COPY / FLATTEN / UNFLATTEN / COMPARE ... in `aegl/src/analysis.cpp`, stateless,
  never trusting a handle). Being a parameter, After Effects owns storing, copying, undoing, saving and handing it to every render:
  there is no sequence_data, no global, no reservation per instance (an empty analysis is the effect's header alone, 64 bytes for Stabilize; the effect defines the codec,
  Stabilize's is `mrd/stabcache.h`: 24 bytes a frame). The flat form IS the blob (explicit little-endian, versioned, checksummed); data
  that does not verify loads as the empty analysis, a newer plug-in's data is kept untouched.
- *How a press stores it:* the SDK's documented way to change a param from `PF_Cmd_USER_CHANGED_PARAM`: the handle in `params[]` is
  resized (`host_resize_handle`: "Handle Value May Change" - written back), overwritten, and the param flagged
  `PF_ChangeFlag_CHANGED_VALUE` (undoable, a project edit). The same press can change another param the same way (Analyze switches
  Motion Source to Analyzed).
- *How a render reads it:* `BuildRecipe` checks the param out in PreRender (after every other param is in the Recipe) and hands the locked
  bytes to the hook's `prepare`, which fills `Recipe::an_state / an[] / an_bytes[] / an_guid`. The Effect Controls' status line reads the
  same value from `params[]`, so what the UI shows and what renders cannot differ (the prototype's status came from a UI-side copy).
- *What a button may call:* layer checkouts (`PF_CHECKOUT_PARAM`, a real render in any selector but UPDATE_PARAMS_UI, where the host
  returns black), progress / abort. NOT the AEGP PF-interface calls (`AEGP_GetEffectLayer`, `AEGP_ConvertEffectToCompTime`, ...): the SDK
  allows them only in FRAME_SETUP, RENDER and EVENT_DRAW (`AE_GeneralPlug.h`). So an analysis covers the layer's own duration
  (`in_data->total_time`), not the comp's work area (documented in the effect). Checkouts are RAII (`aegl::AnalysisFrame`); a failed or
  cancelled analysis changes nothing; the status update never returns an error.
- *Analysis resolution:* Analyze requires the composition at Full resolution and says so otherwise: the first prototype measured at half resolution and the review
  of it found the poses 0.15 px coarser; the stored poses are in full-resolution pixels (a render at any resolution scales them).
- *Bound to its source:* a per-frame 4 x 4 luma signature (8 bytes) is stored; the render compares the current frame with it (CPU in
  `StabRender`, the device in `MrdStabSig` / `MrdStabSigOk`) and matches live a frame that differs. The check needs the neighbour
  frames, so Analyzed still checks them out: it saves the matching, not the upstream renders. A signature is a coarse thumbnail: it tells
  scenes apart, not statistically alike textures (stated in `mrd/stabilize.h`).
- *Tests:* `tests/host/analysis_stabilize_main.cpp` (the mock host's strict parameter-store model: a working copy per UI selector, adoption
  only of what is flagged CHANGED_VALUE, resized handles that move; mutations of either rule fail it), `smoke_stabilize` (the Metal path),
  the generic arbitrary-data protocol in `tests/host/fxtest_main.cpp`.

**Backends**: Metal (macOS), CUDA (Windows/NVIDIA), DirectX 12 compute (Windows/any GPU),
OpenCL (legacy fallback — kept only because the kernel system emits it nearly for free; may be
dropped if it becomes a maintenance tax). GPU pixels are always 32-bit float RGBA
(`SUPPORTS_GPU_RENDER_F32`).

**Single-source kernels**, exactly the SDK sample's proven pipeline (no invention here):
- One `.kernel` file per kernel family, written against `PrGPU/KernelSupport` macros
  (`GF_KERNEL_FUNCTION`), expanded per backend at build time.
- Metal/OpenCL: preprocess → `CreateCString.py` → embedded source string → compiled at
  `GPU_DEVICE_SETUP` (`newLibraryWithSource` / `clBuildProgram`). First-use compile latency is
  acceptable for v0; binary-caching to disk is a later optimization (the sample itself notes
  this).
- CUDA: compiled by `nvcc` at build time, statically linked, `cudart_static.lib`.
  **Deliberate deviation from the brief (user-approved 2026-07-07, "go with the sample
  first")**: the docs (and the brief) prefer the CUDA Driver API, but the SDK sample uses the
  statically-linked Runtime API, and that's what we ship first — it's the pattern with a
  known-good build recipe. Migrating to Driver-API-with-PTX is isolated
  inside one host-side shim (`aegl/gpu_cuda.cpp`) and is on the backlog as a hardening task
  (INF-12). `-arch=sm_50` per the sample embeds PTX, giving JIT forward-compat on newer GPUs;
  match the CUDA toolkit to the AE target (25.4 ↔ CUDA 12.8; re-verify for 26.x, VERIFY V2).
- DirectX: `ParseHLSL.py` → `dxc -T cs_6_5` → `.cso` + root signature shipped as files next to
  the plugin, loaded at DEVICE_SETUP via the SDK's `DirectXUtils`.
- Toolchain env vars (build machines): `CUDA_SDK_BASE_PATH`, `BOOST_BASE_PATH`,
  `DXC_SDK_BASE_PATH`. Boost is used **only** for Boost.Preprocessor (header-only) — vendor
  that subset into `third_party/` (BSL-1.0) so building doesn't depend on a system Boost.

**Rollout order per effect**: CPU (mandatory, always) → Metal (dev machine is Apple Silicon)
→ CUDA + DirectX (needs the Windows rig, RISKS R2) → OpenCL if free. An effect may ship
CPU-only (flags simply omit GPU) — the flag/PiPL pairing is generated, so a CPU-only effect
can't accidentally advertise GPU.

**Numerical parity**: every GPU path is compared to the CPU reference on golden inputs within a
per-effect epsilon declared in the manifest (typical: 2/32768 for arithmetic ops; looser,
stated bounds for iterative/atomics-based kernels). Stochastic effects must match exactly by
construction (shared integer-hash RNG). CPU fallback is verified by test renders with GPU
disabled in AE (Project Settings → Mercury Software Only), per the QA checklist.

**GPU memory**: inputs/outputs arrive as GPU worlds from AE; intermediates via
`PF_GPUDeviceSuite1::CreateGPUWorld/DisposeGPUWorld`; never allocate through backend APIs
directly (keeps AE's VRAM accounting correct).

---

## 7. Transition/compositing engine (highest-leverage call, agreed)

One engine in `mrd_core`, ~80 named effects fall out of it:

```
progress p ∈ [0,1], softness s, invert flag
shape generator:  field F(x,y) ∈ [0,1]        (procedural; one small function per wipe shape)
matte:            M = smoothstep(F, p, s)      (uniform engine: timing, edge softness, invert)
output:           lerp(A, B, M)                (or additive/custom mix for energy transitions)
```

- Each **wipe** = one field function (circle, clock, checker, stripes, cellular, plasma, …)
  plugged into the same engine. New wipe ≈ 30 lines of core code + a manifest.
- Each **dissolve-through-X** = the cross-dissolve driving X's *core renderer* (not the X
  plugin) with an intensity envelope peaking at p=0.5. This works because **every effect's
  renderer is a plain core library function** — plugins are thin shells over core calls, so
  transitions compose renderers directly.
- Cross-cutting controls (progress, softness, invert, wipe angle/center, background policy)
  are one shared param block, so all transitions feel consistent.
- Correction to the brief: the engine lives in the shared core (§4 of the brief said Tier 4 by
  a slip; BACKLOG files it under core infrastructure, proven in Tier 0 by circle wipe +
  dissolve).

---

## 8. Manifests and code generation (PiPL discipline made structural)

Per effect, one declarative manifest is the single source of truth (TOML; see
`effects/blur_gauss/effect.toml` for the live example):

```toml
slug = "blur_gauss"
display = "MRD Gauss Blur"       # generator enforces ≤ 47 chars
match = "MRD_BlurGauss"          # generator enforces repo-wide uniqueness
category = "Blur & Focus"        # must be one of the 10 approved categories
archetype = "neighborhood"
gpu = ["metal"]                  # empty = CPU-only; flags + PiPL follow automatically

[version]
major = 1
minor = 0
bug = 0
stage = "develop"
build = 1

[[params]]
id = "width"
type = "float"
label = "Blur Width"
default = 10.0
min = 0.0
max = 2000.0
slider_min = 0.0
slider_max = 100.0
precision = 1
```

`tools/gen.py` (Python ≥3.11, stdlib-only) emits into `build/gen/<slug>/` (generated files
live in the build tree, never committed; configure re-runs it when manifests change):
- **`pipl.r`** — with OutFlags hex computed from the same flag list the C++ sees;
- **`effect_gen.h`** — name/category/URL constants, `kOutFlags`/`kOutFlags2`, the packed
  version literal, param index enum, and the `aegl::ParamSpec` table — **plus `static_assert`s
  that the PiPL hex literals equal the flag-enum ORs and that the packed version equals
  `PF_VERSION(major,…)`** — PiPL/GlobalSetup mismatch and version drift are compile errors,
  not runtime mysteries (proven working: the first build caught nothing because the tables
  were right, but the assert machinery compiled against the real SDK enums);
- **`registration.cpp`** — `PluginDataEntryFunction2` + `EffectMain` dispatch into AEGL;
- **`effect.cmake`** — variables consumed by `mrd_add_effect()` (targets, kernels, PiPL steps).

Generator-enforced validations: match-name uniqueness repo-wide, name length, approved
category, support URL = `support_url_base + slug`, param-id uniqueness, GPU list ⇒ kernel file
exists. A new effect is: `tools/new_effect.py <slug>` → fill manifest → write `render.cpp`
(a core call) → build.

Param types: `float`, `popup`, `checkbox`, `angle`, `point`, `color`, `layer`,
`gradient_stops` (an arbitrary-data param with a custom UI; §4), and for an effect with `analysis = true`:
`button` (AE's native momentary button; `button = "text"` on its face; `status = true` makes it the disabled
status line whose row name the effect rewrites) and `analysis_data` (a hidden arbitrary-data param; §4,
"Analysis").

**Enabled-when rules.** A param may carry `enabled_when = { param = "<id>", in = [1, 2] }` (or `not_in = [...]`; a
list of such tables means all must hold, at most 4): the param is greyed out in the Effect Controls window while the
named popup (values 1..n, at most 31 items) or checkbox (0 / 1) is outside the list. The generator emits a `UiRule`
table (`aegl/ui_rules.h`: target index, and per condition the controlling index plus a bit set of the values that keep
the target enabled), marks the controlling params `PF_ParamFlag_SUPERVISE`, and sets `PF_OutFlag_SEND_UPDATE_PARAMS_UI`
(GLOBAL_SETUP refuses a rule table without it). AEGL answers `PF_Cmd_UPDATE_PARAMS_UI` (the Effect Controls opened, the
time moved) and `PF_Cmd_USER_CHANGED_PARAM` (a supervised param changed) by calling `PF_UpdateParamUI` on every rule target
with `PF_PUI_DISABLED` set or cleared. It is cosmetic: no value changes, nothing is saved in a project, an old project
gets the rules applied when its controls open. AE only lets a plug-in change `PF_PUI_DISABLED` / the separator flag this
way; hiding a param would need the AEGP stream suite and is not done. Effects without rules link no extra code path
(`ui_rules` is null). Tests: `tests/test_gen_rules.py` (the generator), `mrdtest` (`TestUiRules`, the evaluation) and the
mock-host rig (`CheckUiRules`: every combination of the controlling values through the plug-in's real `EffectMain`).

Hand-written per effect: `render.cpp` (CPU glue into core), optional `kernels/<slug>.kernel`,
optional `supervise.cpp` (custom dynamic UI beyond the declarative `enabled_when` rules below, via
`PF_Cmd_USER_CHANGED_PARAM` / `UPDATE_PARAMS_UI` — AEGL provides the hooks).

---

## 9. Build system

**CMake (≥3.24) as the single orchestrator on both platforms** — Ninja/Xcode on macOS, Ninja or
VS generator on Windows. Rationale over per-effect native projects: ~296 hand-maintained
Xcode/VS projects is untenable (the brief's own conclusion); CMake reproduces every custom
step the SDK samples perform, verified against the sample projects on disk:

- Mac PiPL: `clang -E` style preprocess handled by `Rez` includes → `xcrun Rez` custom command
  → `.rsrc` into the `.plugin` bundle's Resources (replicates the sample's `PBXRezBuildPhase`).
  VERIFY V4: confirm `Rez` availability in the installed Xcode; fallback plan is a small Python
  emitter that writes the compiled PiPL resource directly (format is simple TLV; we already
  generate the source of truth).
- Win PiPL: preprocess `.r` (`cl /EP`) → `Resources/PiPLtool.exe` → `.rcp` → `rc.exe`
  (replicates the sample's custom build steps).
- Kernels: custom commands per backend exactly as §6 (preprocess → CreateCString / nvcc / dxc).
- `mrd_add_effect(<slug>)` wraps all of it; the generator emits the per-effect fragment, so
  adding effect #200 touches zero build files by hand.
- Output layout mirrors AE's plugin folder; `AE_PLUGIN_BUILD_DIR`-style dev deploy for local
  iteration (the SDK's own convention, per `Directory.Build.targets`).
- Warning policy: `-Wall -Wextra` / `/W4`, warnings-as-errors in CI for our code (SDK headers
  wrapped in system-include paths).

---

## 10. Testing

1. **Core unit + golden tests (`mrdtest`, CLI, no AE)** — every core kernel exercised at all
   three depths against golden EXR/PNGs (goldens generated by the float reference path,
   down-converted through the same traits used in production). Runs on every commit; this is
   where "correct at 8/16/32" is actually enforced.
2. **GPU parity harness** — offscreen Metal compute runner on macOS comparing generated Metal
   kernels vs CPU reference within manifest epsilon; CUDA/DX equivalents on the Windows rig
   when it exists. Same golden inputs as (1).
3. **Static analysis gate** — `ae-plugin-thread-safety` on every built binary + the
   no-mutable-globals lint.
4. **In-host manual QA** — `docs/QA_CHECKLIST.md`: per effect, 8/16/32bpc, GPU on vs Mercury
   Software Only, MFR on, half/quarter res, comp-bigger-than-layer, and the archetype-specific
   rect checks. Required for Definition of Done; scriptable-host automation (aerender smoke
   renders) is a later nice-to-have.

---

## 11. Repo layout

```
suite.toml                     # branding + global config (single source, §1)
BACKLOG.md  CHANGELOG.md       # status of every item; one entry per change
docs/                          # this file, DEPTH_ENGINE, QA_CHECKLIST, RISKS, WORKFLOW, the effect catalog
cmake/                         # SDK discovery, mrd_add_effect(), PiPL / kernel embedding, the depth model
core/                          # mrd_core: image, sampling, convolve, noise, color, warp, depth,
                               #   transition engine, per-family effect renderers; kernels/ (GPU sources)
aegl/                          # mrd_aegl: SmartFX lifecycle, archetypes, param runtime, GPU host shims,
                               #   custom Effect Controls UI, analysis, the Core ML depth backend
effects/<slug>/                # effect.toml (the manifest) + render.cpp + gpu.cpp + kernels/
tools/                         # gen.py (manifest -> PiPL / header / registration), new_effect.py,
                               #   thread-safety scan, catalog, public export
tests/                         # mrdtest, Metal smokes, the mock-host rig (host/)
afterEffectsSDKInside/         # optional: an unpacked AE SDK (not in the repository; git-ignored)
```

---

## 12. Deviations from the brief, and open VERIFY items

**Deviations (deliberate, argued above):**
1. **CUDA Runtime-static first, Driver API later** (§6) — sample-proven path first; migration
   isolated and backlogged.
2. **Transition engine is core infrastructure, not Tier 4** (§7) — proven in Tier 0.
3. **Every effect renderer is a core library function; plugins are shells** — stronger than the
   brief's "keep math decoupled," and it's what makes dissolve-through-X thin and testing
   host-free.
4. **OpenCL kept only while free**; DirectX is the Windows breadth path.
5. **Brief's PiPL sketch extended** with what the real sample requires: `AE_PiPL_Version`,
   packed `AE_Effect_Version`, per-arch code entry properties, and the
   `PluginDataEntryFunction2` export alongside `EffectMain`.

**VERIFY (unknowns to resolve, flagged not guessed):**
- **V1 — SDK vintage: RESOLVED 2026-07-07.** Per the user: there is no 26.x SDK release; the
  25.6 SDK is the current, correct SDK for AE 2026. Building against it is the intended state,
  not a stopgap. Re-check only when Adobe ships a newer SDK.
- **V2 — CUDA/toolchain pairing**: docs state 25.4 ↔ CUDA 12.8; re-check the
  gpu-build-instructions page when setting up the Windows builder (INF-08).
- **V3 — BoundsGrowingOp behavior: ANSWERED 2026-07-08 by in-host evidence** (blur found it
  before glow did): SmartFX rect expansion alone is NOT sufficient — without
  `PF_OutFlag_I_EXPAND_BUFFER` at GLOBAL_SETUP, AE never requests pixels beyond the layer
  bounds and the spread is cropped to a hard rectangle (header `AE_Effect.h:663-668`; the
  Resizer sample sets the flag). The generator now emits it for `neighborhood` and
  `bounds_growing` archetypes (commit 81abf21). Final confirmation = user retest; glow/drop
  shadow will re-exercise it.
- **V4 — Rez: RESOLVED 2026-07-07.** `Rez` ships with the Xcode Command Line Tools
  (`/Library/Developer/CommandLineTools/usr/bin/Rez`) and is wired into the build; the PiPL it
  produces was decompiled with DeRez and verified property-by-property. Python emitter
  fallback (INF-14) stays parked unless a future toolchain drops Rez.
- **V5 — `PF_OutFlag_DEEP_COLOR_AWARE` + `PIX_INDEPENDENT` defaults**: sample sets both in
  out_flags; adopt as default flag set after re-reading their doc entries when writing AEGL.
- **V6 — Color-managed projects (OCIO)**: confirm what working space GPU/CPU worlds arrive in
  under AE 25/26 color management and whether any new suite should modulate the sRGB↔linear
  helpers. Until then the "Process Linear" toggle is labeled approximate.
- **V7 — Windows ARM64**: `CodeWinARM64` + ARM64 vcxproj configs exist in the 25.6 SDK; out of
  scope for v0 but re-evaluate at Tier 5+ (CUDA story on winarm is different).
