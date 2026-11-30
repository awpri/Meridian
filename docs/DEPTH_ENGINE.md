# Meridian — The depth estimation engine

`mrd/depth.h` (`core/src/depth.cpp`), device mirror `core/kernels/mrd_depth_device.h` +
`mrd_depth_kernels.h`, host-independent GPU dispatch plan `mrd/depth_gpu.h`, effect-side helpers
`aegl/depth_effect.h` and `aegl/depth_source.h`, the neural backend `mrd/depth_net.h` + `aegl/depth_coreml.h` (section 9).
Consumers: **MRD Depth Estimate** (the depth map as a layer, for any Z effect; Method = Classic / AI) and every Z effect with
a **Depth Source** popup — **MRD Z Defocus, Z Blur, Z Convolve, Z Fog, Z Fog Exp, Z Glow** (Depth Layer / Layer Brightness /
Estimated (Classic) / Estimated (AI)) and **MRD Z Comp** (Depth Layers / Estimated (Classic) / Estimated (AI)).

This note says what the engine is, what it measured on, and — more important — what it cannot do
and why a trained network is the route to high accuracy. It starts with how to use depth in a project.

## How to use depth

A Z effect (MRD Z Defocus, Z Blur, Z Convolve, Z Fog, Z Fog Exp, Z Glow, Z Comp) needs to know how far away each pixel is. There are
three ways to tell it, chosen with **Depth Source**. MRD Z Comp has three items (Depth Layers, Estimated (Classic), Estimated (AI)): it estimates
Depth A from this layer and Depth B from Layer B, each relative to its own picture (section 9):

| | **Estimated (AI)** | **Estimated (Classic)** | **Depth Layer** |
|---|---|---|---|
| What it is | a trained neural network (Depth Anything V2 Small, through Core ML) reads this layer's own video | the effect works the depth out from this layer's own video with MRD Depth Estimate's hand-built cues (ground plane, haze, sharpness, parallax) at their default settings | you give it a gray image in which brightness is distance: a rendered Z pass, a painted gradient, or *MRD Depth Estimate applied to a copy of the footage* |
| Setup | none; needs the model file (section 9) and Apple silicon / macOS | none | build the depth layer (below), then choose it in **Depth** |
| Control over the map | none (Depth Is flips it); for control apply MRD Depth Estimate (Method = AI) to a copy and use that as the Depth layer | none (Depth Is flips it) | all of MRD Depth Estimate's controls (Contrast, Gamma, Smoothing, Temporal Frames, and for Method = Classic Horizon, Ground Prior, Atmosphere, Sharpness, Parallax) — or any other image |
| The Depth layer menu | greyed out (ignored) | greyed out (ignored) | used |
| Use it for | smoke, interiors, flat scenes, people against walls, anything without a horizon (section 7 lists what the Classic cues cannot do); section 9 lists what the network cannot | footage with a ground plane, a horizon or a moving camera; no model file, no Apple silicon needed | a real Z pass; anything where the estimate needs help; the same map in several Z effects |

When the model file is missing, Estimated (AI) renders the Classic estimate and the popup's name says so ("Depth Source (AI model missing)").

**Layer Brightness** (the other Depth Source item, and what projects saved before Depth Source existed use) is Depth
Layer that falls back to this layer's own brightness when no Depth layer is chosen.

**To use MRD Depth Estimate as a depth layer** (the same recipe works for every Z effect; Method = AI gives the neural map):

1. Duplicate the footage layer (Cmd/Ctrl + D). The copy only provides depth.
2. Apply **MRD Depth Estimate** to the **copy** (Show = Depth; Method = Classic or AI; leave Near Is on Black Is Near, which matches the Z effects'
   default Depth Is).
3. Turn the copy's eye (Video switch) **off**. A layer with its eye off is still read as a Depth layer.
4. Apply the Z effect to the **original** layer. Set Depth Source = Depth Layer (or Layer Brightness), and in **Depth** pick
   the copy.
5. Set the second menu next to the Depth layer menu to **Effects & Masks**. It chooses which stage of the copy is read:
   *Source* is the footage before MRD Depth Estimate (you would defocus by the picture's brightness), *Effects & Masks* is
   the footage after it — the depth map. This is the usual mistake.
6. Keep the copy the same size and time as the original (the depth map is laid over the picture 1:1), and Depth Is on Black
   Is Near for a map in which white = far.

Setting the focus: Show = **Blur Amount** (white = fully blurred, black = sharp) or **In Focus Zone** (the sharp area tinted
with Zone Color), then move Focus Depth. Focus Depth is a position on this map's gray scale, so it is not the same number
for two shots (section 7, item 4).

**Depth Smooth** (Z Defocus, Z Blur, Z Convolve, Z Fog, Z Fog Exp) blurs the depth map before it is used, so the focus
edges are soft. With an Estimated source, the smoothing repeats the frame's edge pixels. With a Depth layer or Layer Brightness the
map used to fade toward black past the frame's border, which can bring a band along the border into focus; Z Defocus's
**Extend Depth Edges** checkbox turns the edge-repeating on (off by default so old projects render as they did; greyed
out for the Estimated sources, which always do it). Z Blur and Z Convolve have the same Depth Smooth border ring with a Depth layer
or Layer Brightness (a follow-up; the Estimated sources do not have it).

## 1. What it is

A **classical, multi-cue, video-stable estimator of relative depth from the picture alone**. It returns
a normalized **near-ness** per pixel (1 = near, 0 = far; disparity-like: linear in 1 / distance, the
domain a lens's circle of confusion is linear in). It is not metric depth, has no absolute scale, and
only orders things; the Depth Is popup of a Z effect decides which end of the gray scale is "near".

The classical engine is deliberately *not* a neural network: it is fast on the GPU (about 10 ms for a 1080p frame and a
5-frame window on an M4 Pro), deterministic across devices to float rounding, temporally stable by
construction, and has no model to ship. The price is accuracy on anything the cues do not explain
(section 7). `DepthBackend` (section 5) is the seam where a trained network replaces the cue stack:
section 9 is that network (Estimated (AI)), an option beside the classical estimator, which stays the default and the fallback.

## 2. Pipeline

Everything runs on a **working grid** of about 480 cells on the long side (`cell = ceil(long side /
480)` px, capped at 16, anchored at the layer's origin — so a half-resolution preview lands on the
same grid as a full render), then returns to full resolution along the picture's own edges. Every
stage has a statement-for-statement device mirror; "cell" = one `cell x cell` block of the layer.

| # | Stage | What it does |
|---|---|---|
| 1 | Down | per frame, per cell: the alpha-weighted mean color, alpha, luma variance and the mean absolute luma difference at pixel lags 1 and 2 (`G1`, `G2` — the sharpness cue's raw material) |
| 2 | Temporal | the centre frame's cells averaged with the frames around it: triangle weight in time x a Gaussian gate on the cell's own color difference to the centre frame (a bilateral filter in time: noise and flicker average out, moving detail keeps its own frame) |
| 3 | Cues | per cell, from the stabilized cells, each with a confidence (flat or dark cells carry nothing): **haze** (dark channel over 7 x 7 cells — far when high), **detail** (mean gradient over 9 x 9 — near), **saturation** (near), **sharpness** `2 - G2/G1` over 5 x 5 (a white-noise-sharp texture has `G2 = G1`, a smooth / defocused one `G2 = 2 G1` — near) |
| 4 | Parallax | per adjacent frame pair `(cur, cur +- 1)`: the neighbour's **exposure matched** to the centre frame's (a global gain; a flicker of a few percent otherwise moves the block matches), then `mrd/flow.h` (block matching, integer) on the working-grid frames; the **global motion (the median vector) is removed**, the residual projected on its principal axis (oriented so the ground nearer the bottom is nearer; with no vertical trend the heavy tail is near — inverse depth is right-skewed), normalized by the 5th..95th percentile range of the valid blocks (interpolated: each integer vector's mass is spread over +-0.5 px, so a few blocks changing bin move the percentile by a fraction of a pixel, not a whole one) -> a near-ness per cell, read from the **mean of the median-filtered vectors over 5 x 5 blocks** (the integer vectors step by whole pixels as the camera moves; averaging turns a ramp's staircase back into a ramp, the guided filter restores the edges). The pair's confidence needs a spread of residual motion (IQR), an anisotropic residual, enough blocks, over a quarter of them moving, **moving blocks that agree with their neighbours** (noise, or a flicker the match did not remove, makes vectors that agree with nobody) **and a residual that is not a similarity** (the share of the residual energy a zoom + roll about the picture explains, `sim`: ~1 for a lens zoom or a camera roll, ~0.05 - 0.1 for a lateral dolly; the isotropy test alone let a 3 % zoom through on a 16:9 frame). A static scene, a lens zoom, a roll and flat areas carry no parallax. |
| 5 | Rows | the median / IQR of each atmospheric cue along every row (32-bin histogram, interpolated): "what is typical at this height" |
| 6 | Fuse | `prior(y)` (the ground plane's near-ness: linear in the row below the horizon, 0 above; the horizon is user-set or, auto, where the top-connected smooth bright band — the sky — ends, as the median over columns) + the **deviation of each cue from its row median**, scaled by the cue's measured slope against the prior, dead-banded, Huber-clamped, and weighted by confidence and by how well the cue's vertical trend agrees with its physical direction (`trust`); parallax, where it measures, takes over from the monocular cues — **except in the sky** (cells above their column's sky boundary, ramping in over 3 cells): clouds carry vectors, but the sky is far. A cue that carries nothing leaves the prior alone. |
| 7 | Guide | a **guided filter** (He & Sun) at the working grid, the cells' own luma as the guide, a `(2 gr + 1)^2` window (`gr = 8` cells) done as two separable sums: per cell `a, b` with `q = a Y + b` |
| 8 | Apply | per output pixel: `a, b` interpolated bilinearly between cell centers and applied to the **full-resolution pixel's luma**, so depth edges follow image edges; then contrast / gamma / polarity / the overlay |

GPU chain (`mrd/depth_gpu.h`, one command stream, 19 kernels): `MrdDepthDown` x frames ->
`MrdDepthTemporal` x frames -> `MrdDepthCue`, `MrdDepthSky` -> per pair `MrdDepthLumaRow` /
`GainStat` / `GainApply`, `MrdFlowDown` / `Coarse` / `Refine`, `MrdDepthParSmooth` / `ParStats` /
`ParCell` -> `MrdDepthRows`, `MrdDepthGlobal` (the horizon, the cues' calibration and the per-column sky rows, one `(3 + wc) x 1` world) -> `MrdDepthFuse` -> `MrdDepthGuideH` / `GuideAB` ->
`MrdDepthApply`. Scratch worlds are sized by the working grid (about 2 MB per frame at 1080p), not by
the layer. The plan is a template over a host backend, so After Effects (`aegl::depth_detail::AeGpu`)
and the Metal parity smoke run the very same dispatch list.

The estimate needs every frame whole (the grid, the row statistics and the guided filter never
depend on the ROI), so the effects pad globally like the motion-compensated time effects. Rendering
a window gives bit-identical pixels to cropping the whole render (tested).

## 3. Determinism

- **Exact on every device:** the working grid, the flow vectors (integer), the histograms (integer counts) and the percentiles' integer sums,
  the validity / coherence counts, the similarity fit's numerators (64-bit integers; only the final ratio is float) and the block means (sums of
  small integers).
- **Float rounding only:** box sums, the guided filter's solve, `exp` / `sqrt` / `atan2` / `pow`. CPU, Metal and OpenCL differ in the last ulps. A cell
  whose value sits exactly on a histogram bin edge, a flow tie, or the sky classifier's smoothness threshold can flip on a device whose last ulp
  differs: the interpolated median moves by at most one bin; a sky boundary column moves by a row or two (1 column of 480 in two of the six smoke
  configurations — and only where parallax has no weight anyway). Measured CPU vs Metal on the synthetic scenes (six configurations,
  `build/tests/smoke_depth_estimate`): cell statistics within 4.2e-7, cue maps within 8.4e-6, fused near-ness within 1.3e-6, parallax statistics
  (including the similarity share) within 1.2e-7, the exported map within 4.1e-6 max and 2.7e-7 mean — and in one configuration one row-median
  value (of about 3,200) 1.9e-4 off, a cell sitting on a histogram bin edge. Through the real plug-in (the Metal mock-host rig, the plug-in's own
  glue on 64 x 48 frames): GPU vs CPU 32f max 4.8e-6.
- The 8/16-bit CPU paths round the cell colors (an 8-bit frame's cells are 8-bit means); the GPU path always sees float frames. Same estimate to
  rounding: through the rig 8-bit vs 32f max 7.5 LSB at 6 of ~30,000 values over 4 LSB (a different flow vector or histogram bin in a block, amplified
  by Gamma < 1), 16-bit max 8 LSB16.
- Not claimed: bit-identity between the CPU and the GPU, or across GPUs with different fast-math.

## 4. Controls (MRD Depth Estimate)

Near Is (Black / White Is Near; Black matches the Z effects' default), Contrast, Gamma, Smoothing
(the guided filter's regularization: how closely depth edges follow image edges), Temporal Frames
(0..3 frames each side; 2 default), Ground Prior, Auto Horizon / Horizon, Atmosphere, Sharpness,
Parallax (gains on the cue groups), Show Depth / Overlay (blue far -> red near over the picture), and
**Method** (the last parameter): Classic (default) or AI (section 9). With Method = AI the classical-cue controls (Ground Prior, Auto Horizon,
Horizon, Atmosphere, Sharpness, Parallax) are greyed out and do nothing; Temporal Frames, Smoothing, Near Is, Contrast, Gamma and Show still apply.

A Z effect's *Depth Source = Estimated (Classic)* uses the Classic defaults with a 5-frame window and reads the
map as far = white: leave Depth Is on Black Is Near, or flip it to invert the estimate. *Estimated (AI)* does the same with the network.
For control, apply MRD Depth Estimate to a copy of the layer and use that as the Depth layer (see *How to use depth*,
the top of this note).

## 5. The backend seam

```cpp
class DepthBackend {
public:
    virtual const char* Name() const = 0;
    virtual void EstimateWork(const DepthArgs&, DepthWork&) const = 0;  // fills w.near (1 = near) per grid cell
};
std::unique_ptr<DepthBackend> MakeClassicalDepthBackend();   // stages 3-6; a null backend = this one
DepthAnalyze(frames, args, work, backend);                   // stages 1-6 with the given backend
DepthSynthesize(cur, args, work, dst);                       // stages 7-8 (shared by every backend)
```

A backend turns the temporally stabilized working-grid frame (`w.SA`, `w.grid`) into a near-ness per
cell; the guided upsampling against the full-resolution picture, the contrast / gamma / polarity
export and the overlay are shared. The tests plug a ramp backend through it.

The classical estimator is `MakeClassicalDepthBackend()`; the neural backend (`mrd::NeuralDepthBackend`, section 9) is the second implementation.
It fills `w.near` and sets `DepthWork::estimator` (0 classical, 1 neural, 2 neural asked for but the classical one ran) so the caller can say which.
The network itself sits behind a second, smaller interface (`mrd::DepthNet`: one 518 x 392 BGRA8 picture in, a 518 x 392 float map out), so the
backend's maths is tested with fake networks and the Core ML object is one file (`aegl/src/depth_coreml.mm`).

The probe that chose the network (`tools/coreml_depth_probe.swift`, the model compiled with `xcrun coremlcompiler`, all compute units, this M4 Pro):
input `image` is a 518 x 392 **BGRA8** image, output `depth` a 518 x 392 **OneComponent16Half** image — relative inverse depth, larger = nearer,
**min-max normalized per image** (the ranges seen were 0.0 .. 0.9995 and 0.004 .. 1.0 on two frames), i.e. its scale and shift float from frame to
frame. A prediction takes **22.3 ms** median on the Neural Engine (24 ms on the GPU, 49 ms on the CPU).

## 6. Measured

All numbers are on the synthetic ground-truth scenes of `tests/depth_scenes.h` (a textured receding
ground plane to a horizon under a sky, three textured fronto-parallel boxes standing on it at 5 / 9 /
16 m; ray-cast with 2 x 2 supersampling, per-pixel exact depth; sensor noise sigma 0.01, 8-bit
quantization; a translating camera moves 0.12 m between frames unless said otherwise). The scenes obey the
physics the cues assume — texture detail fades with the pixel's footprint (lost sharpness, texture
gradient), distance haze, parallax proportional to 1 / Z — so they test whether the estimator *uses* its
cues correctly. **They say nothing about footage that violates those assumptions; no real footage with
ground truth was available.** The numbers below are from the finished engine (after the review fixes
of 2026-10-06); `tests/mrdtest.cpp` `TestDepth` asserts the ones marked (T) and prints them.

Spearman rank correlation of the exported near-ness with 1 / Z, all pixels / non-sky pixels (the sky is a
free win for "all"; non-sky is the honest column):

| Scene | 480 x 270 | 1920 x 1080 |
|---|---|---|
| single frame (T: > 0.90 / 0.75) | 0.925 / 0.809 | 0.920 / 0.795 |
| two frames, translating camera: first frame of a clip (cur + next) (T: > 0.93 / 0.88) | 0.953 / 0.928 | 0.958 / 0.941 |
| two frames: last frame of a clip (previous + cur) (T) | 0.952 / 0.930 | |
| three frames (+-0.12 m) (T: > 0.93 / 0.88) | 0.952 / 0.930 | 0.959 / 0.942 |
| a camera moving 0.1 m per frame, noise 0.02, +-3 % flicker, 3-frame windows, mean over 5 frames (T) | 0.951 / 0.911 | |

How much the camera must move (two frames, non-sky): 0.02 m and 0.04 m a frame (under about 4 px of motion at the nearest box) are **below the
gate** — no pair is used, the result is the single-frame one (0.808); 0.08 m 0.924; 0.12 m 0.928; 0.25 m 0.902; 0.50 m is past the flow's search
range and gated again (0.810). A static camera with a box moving through the shot: gated (0.809), not polluted.

Ablations and failures (480 x 270, single frame unless said otherwise; all / non-sky):

| Case | Spearman |
|---|---|
| no atmosphere and no sharpness cue (ground prior only) | 0.904 / 0.787 |
| no haze, no texture fade, no sky | 0.880 / 0.734 (with parallax, 3 frames: 0.958 / 0.940) |
| sensor noise 0.06 / low light (gain 0.15) | 0.929 / 0.821; 0.915 / 0.787 |
| shallow depth of field, focus 9 m (the scene's thin-lens defocus) | 0.921 - 0.925 / 0.803 - 0.811 |
| **ground prior off (Ground Prior 0)** | **-0.063 / -0.183** (with 3 frames of parallax 0.527 / 0.706) |
| **picture upside down** (the ground at the top) | **-0.916 / -0.795** (with parallax -0.926 / -0.916: the sign of the parallax follows the same prior) |
| lens zoom +-1 % / +-3 % per frame, 3 frames | 0.808 / 0.808 (gated; **0.32 before the similarity gate**) |
| lens zoom +-6 % per frame | 0.767 (one pair leaks through at confidence 0.16) |
| camera roll +-0.3 deg / +-1 deg per frame | 0.812 / 0.810 (gated) |
| zoom +-3 % **and** a lateral dolly | 0.846 (the gate also discards part of the dolly) |
| roll +-1 deg **and** a lateral dolly | 0.932 |

Read: the **ground plane prior carries a single frame** (without it, or with the picture upside down, the order is lost or reversed); the
atmospheric and sharpness cues add 0.02; **motion parallax is the one cue that separates the boxes from the ground** (non-sky 0.81 -> 0.93;
box means 0.84 / 0.41 / 0.16 for z 5 / 9 / 16 (T: ordered with a margin of 0.03)) and it only exists when the camera translates by
more than a few pixels and less than the search range. A zoom or a roll is not translation and is rejected. The shallow-depth-of-field row
shows no loss on this scene, which only means the synthetic defocus does not break the sharpness cue; real bokeh was not tested.

- **Temporal stability, static camera** (static scene, independent noise sigma 0.02 and +-3 % exposure flicker each frame): mean frame-to-frame
  change of the exported map **0.0014 with a 5-frame window, 0.0024 without** (1 level = 0.0039) (T: < 0.003 and < 0.7 x the single frame's).
- **Temporal stability, moving camera — the weak spot.** The same noise and flicker, a camera moving 0.1 m a frame, 3-frame windows: mean change
  **0.017 per frame** (4 levels of 255; the sky 0.003) (T: < 0.035, sky < 0.01), the single-frame estimator on the same frames 0.009. The parallax
  cue is built from integer block vectors that step by whole working pixels as the camera moves, so it shimmers (about 0.02 in the boxes and 0.03 on the
  ground); the first version measured **0.037** (the sky alone 0.04: cloud vectors lifted the sky to 0.15 near and moved it). What cut it: the
  sky no longer takes parallax (sky 0.04 -> 0.003), the block means (-20 %), interpolated percentiles (-7 %). In a defocus effect a change of 0.02
  is about 0.8 px of circle of confusion at Max Blur 40; a longer window does not help (the cue is per pair); the real fix is sub-pixel vectors, which
  the integer flow engine (shared with Retime and Frame Repair) does not produce.
- **Depth-edge alignment** (the near box's left edge, the strongest 2-px step of the estimate within +-6 px of the true edge): mean offset **1.2 px at
  480 x 270 and 1.2 px at 1920 x 1080** (T: < 3 px). The step across the edge is 0.105 at 480 x 270 but 0.038 over +-4 px at 1920 x 1080: the
  discontinuity is centred on the true edge but about three working cells (12 px) wide at 1080p (the flow's own ramp is 8 - 16 working px wide).
- **Real footage.** The one real clip on the machine (`shrink.mov` from the After Effects SDK samples: 96 x 72, 89 frames, handheld, a toddler in a
  kitchen sink, heavily compressed) was looked at **with the first version of the engine**: a smooth bottom-near / top-far gradient with the sink
  counter brighter than the dark background, the child not separated from the counter, no parallax pair used, no horizon found, the map changing
  0.006 per frame against 0.018 for the picture's luma. It could not be re-run on the finished engine: it is Sorenson Video, which this macOS has no
  decoder for. That is the monocular result of section 7, item 1, on real footage; **nothing about real footage with parallax is known.**
- **Speed**, Apple M4 Pro, 1920 x 1080, `MRD_DEPTH_BENCH=1 build/tests/smoke_depth_estimate` (best of 5 for the GPU, best of 3 for the CPU; three runs
  of the whole benchmark; the CPU is one thread at -O2 on float frames — 8-bit frames: 37 / 87 / 107 ms):

| Window | CPU (1 thread, -O2) | Metal (GPU time) | Metal (wall, incl. scratch worlds) |
|---|---|---|---|
| 1 frame | 46 ms | 1.7 - 3.1 ms | 3.4 - 5.3 ms |
| 3 frames (1 pair each side) | 91 - 93 ms | 10.1 ms | 12.8 - 14.3 ms |
| 5 frames | 109 - 110 ms | 10.6 ms | 13.6 - 15.1 ms |

  The project builds without an optimization flag; `core/CMakeLists.txt` compiles `depth.cpp` and `flow.cpp` at -O2 in that case (unoptimized the
  same 5-frame frame takes about 1.4 s). Each flow pair costs about 4.5 ms of GPU time. `MrdDepthParStats` and `MrdDepthGlobal` are single-thread
  kernels over a few thousand elements and `MrdFlowRefine` is a long per-thread loop: no Metal watchdog risk seen. For comparison the Core ML network
  takes 22.3 ms (section 5).

## 7. What the classical engine can and cannot do

**Works when** the picture has what the cues need: an outdoor or open scene with a visible horizon,
a ground plane, hazier distance, sharper foreground texture; or a camera that translates (dolly,
truck, a car window) so parallax fills in; static footage that is clean enough for the row statistics.

**Cannot, and why:**

1. **Objects standing on the ground.** Monocular depth of an object is the depth of its contact
   point with the ground. The engine has no contact or occlusion reasoning, so a box, a person or a
   tree gets the ground prior of each of its own rows (taller = farther at the top) until a cue or
   parallax says otherwise. In the synthetic scene this is why non-sky correlation stays at 0.81 for a
   single frame. A network learns "this is a person; this is where they stand".
2. **Anything that looks like a cue but is not.** A bright smooth wall or ceiling at the top of the
   frame is "sky" (far); a dark foreground has no cue confidence and takes the prior; a flat frontal
   wall gets a ground gradient it does not have; a strongly defocused foreground (shallow depth of
   field, bokeh) looks "far" to the sharpness cue; fog banks, backlit haze or a graded look change the
   atmospheric rows; reflections and mirrors have the depth of the reflected scene.
3. **Orientation priors.** The ground is assumed to be the bottom of the frame. Aerial, top-down,
   upside-down or tilted-horizon footage is wrong — measured: an upside-down picture comes out almost exactly
   reversed (-0.92), and the parallax cue's sign follows the same prior, so it does not rescue it; the
   manual Horizon and Ground Prior controls only limit the damage (Ground Prior 0 loses the order too).
4. **Scale.** Output is an ordering in an inverse-depth-like domain, not meters; two shots of the
   same scene at different focal lengths give different gray scales. Focus Depth settings made on one
   shot do not carry to another.
5. **Parallax needs translation, and enough of it, and is noisier than the monocular result.** A tripod, a
   pan, a lens zoom or a roll has none, so the result is monocular (a zoom of 3 % a frame used to leak
   through and cost 0.5 of rank correlation; a similarity gate stops it, a 6 % crash zoom still leaks a little).
   A slow dolly (under about 1.5 px of residual motion spread per frame at the working grid; 2 - 4 cm a frame
   in the synthetic scene) is below the gate, and one that moves more than the flow's search range (0.5 m a
   frame there) is gated too. Moving subjects with a static camera are gated (a third of the blocks must
   move coherently), but a large moving subject on a dolly will pollute the field. A zoom combined with a
   dolly loses part of the dolly's parallax. When parallax is on it shimmers by about 0.017 a frame (static
   camera: 0.0014), see section 6.
6. **Texture-less and repeating areas** (sky, walls, water, checkerboards) give no flow and no cue
   confidence; their depth comes from the prior and the guided filter.
7. **No semantics, no instance edges.** The guide is the picture's luma: two surfaces of equal luma
   at different depths share an edge-less depth, and a luma edge inside one surface (a stripe, a
   shadow) can steal a depth edge.
8. **Scene cuts and rapid changes** are handled by the temporal gate (differing cells do not average)
   and the coherence gate, but the frame at a cut has a one-sided window.

**Why a neural backend is the route to high accuracy.** Monocular depth is ill-posed: the same image
fits many scenes. What resolves it in practice is learned knowledge — object categories and their
usual size, where things stand, occlusion order, scene layout — which a hand-built cue stack cannot
encode (items 1 - 4 above are exactly this knowledge). A trained model such as Depth Anything V2
produces relative depth with sharp object boundaries and no need for a visible horizon; what it lacks
is temporal consistency (its scale and shift float per frame) and determinism across devices — the
two things this engine already provides around it (stages 2, 7, 8, and section 9's per-frame robust range and temporal blend). That is
section 9 (Estimated (AI)): the classical estimator stays the default and the fallback, the network is an option beside it. Not done: using the
classical parallax as a cue to constrain the network's scale between frames.

## 8. Verification status

- `build/tests/mrdtest` (`TestDepth`, `TestZDefocusEstimated`): the grid, the cell statistics, the temporal gate, the export mapping, the scene
  measurements of section 6 with their thresholds (single frame, two frames at either end of a clip, three frames, slow dolly, zoom, roll, a
  moving camera's stability, the sky, box ordering, edge alignment, static stability), ROI independence, determinism, the backend seam, degenerate
  inputs (1 x 1, fully transparent, black, white, absent frames, a window without a current frame or with weight 0 there, a window longer than the engine's),
  and the Z Defocus composition (the estimated plane through the relief engine's depth blur: gradient kept 1.00 in the focus band, 0.50 in the near
  foreground, 0.18 in the far ground). The whole of `mrdtest` also passes under AddressSanitizer + UndefinedBehaviorSanitizer (RelWithDebInfo).
- `build/tests/smoke_depth_estimate` (Metal): compiles the embedded source as After Effects does, creates a pipeline state for each of the 19
  kernels, runs the plug-in's own dispatch plan against the CPU engine on six scene configurations (static, parallax with exposure flicker, 5 frames
  at cell size 2, a 500 x 282 overlay with partial cells, a 37 x 23 layer, an offset 301 x 177 window) and reports the maximum / mean difference of
  every stage. `build/tests/smoke_gpu_table` covers the kernel table that holds MRD Z Defocus's 22.
- **The plug-ins' own glue, headlessly: the Metal mock-host rig** (`cmake -DMRD_METAL_RIG=ON`, `ctest -L metalrig`, CHANGELOG 2026-10-06):
  `fxtest_metal_depth_estimate` and `fxtest_metal_z_defocus` drive the BUILT plug-ins' real `EffectMain` through pre-render, the frame checkouts of
  the neighbouring frames (the host dims and shifts them by 2 px a frame), CPU and GPU renders, ROI, 8 / 16 / 32 bpc, half resolution and the
  Z Defocus Estimated hand-off to the relief engine (the random parameter sets include Depth Source = Estimated): both pass; GPU vs CPU 4.8e-6 (Depth
  Estimate) and 3.8e-6 (Z Defocus) at most.
- **Depth Smooth at the frame's edges** (2026-10-06, `TestZDefocusDepthSmoothEdges`, `CheckZDefocusDepthEdges` in the rig): the estimated plane
  smoothed by the relief engine equals a Gaussian of the plane with its edge pixels repeated (CoC map vs an independent reference 1.1e-6), a flat plane
  stays flat to the last pixel, and a layer with the same color in every column renders a Blur Amount map that is the same in every column, on the CPU
  and on Metal. The classic edges (Depth layer / Layer Brightness without Extend Depth Edges) are asserted to keep their fade.
- **Z Defocus's Effect Controls** (`CheckZDefocusUi`, `CheckUiRules`): Depth and Extend Depth Edges are greyed out exactly while Depth Source = Estimated,
  through the plug-in's real `PF_Cmd_UPDATE_PARAMS_UI` and `PF_Cmd_USER_CHANGED_PARAM` handlers.
- **Estimated (AI)** (CHANGELOG 2026-10-07; section 9): `mrdtest` `TestDepthNeural` (fake networks: the layouts, pack / unpack, the robust range, the temporal
  blend, the ground truth through the whole path, the network's scale and shift cancelling, failure and missing-model fallbacks, degenerate layers),
  `smoke_depth_coreml` (the real model: the plug-in path against a direct Core ML run, bit for bit; the missing-model and damaged-model fallbacks; the
  remembered predictions; eight threads), `smoke_depth_estimate` (the neural GPU plan against the CPU engine with a stand-in network, and with
  `MRD_DEPTH_BENCH=1` the real network's cost on the GPU path) and the Metal rig on all eight plug-ins with an AI item (`CheckDepthAi`: with the model
  missing the popup's name says so and the render is exactly the Classic estimate, CPU and GPU; with the model, repeatable, GPU = CPU to 1e-5, a sub-rect
  render equals the crop of the full one).
- **Not verified headlessly:** drawing and behavior inside After Effects (the parameter UI, whether After Effects greys the Depth layer out the way the mock
  host records it, how After Effects caches and invalidates the
  neighbouring-frame checkouts, GPU / CPU fallback switching on a real machine), the Linux OpenCL rig (`tests/host`, Linux only; its `[test]`
  tolerances were set from the Metal rig's measurements), the in-host smoke script, the mock host's frames (a rigid shift: no parallax) as a test of the
  parallax path inside the plug-in. Real footage: only the three clips of section 9's look, with no ground truth. Estimated (AI) inside After Effects
  (nothing of it has been run in a host: docs/QA_CHECKLIST.md items 10 - 19).

## 9. The neural backend: Estimated (AI)

**What it is.** Depth Anything V2 Small (Apple's Core ML conversion, float16, Apache-2.0: `THIRD_PARTY_NOTICES.md`) behind the `DepthBackend` seam.
`mrd::NeuralDepthBackend` (`core/include/mrd/depth_net.h`, `core/src/depth_net.cpp`) is everything around the network; `aegl::SharedDepthNet`
(`aegl/depth_coreml.h`, `aegl/src/depth_coreml.mm`, Apple only; `depth_coreml_stub.cpp` elsewhere, never ready) is the Core ML object. It is offered as
**Method = AI** on MRD Depth Estimate and as **Depth Source = Estimated (AI)** on every Z effect (Z Defocus, Z Blur, Z Convolve, Z Fog, Z Fog Exp, Z Glow;
Z Comp: Depth A is the estimate of this layer, Depth B the estimate of Layer B). No other manifest has a depth-named layer parameter (the other layer
parameters are displacement / bump / matte / blend layers, not depth), so nothing else needed the option. The defaults keep the old behavior (Depth Source =
Layer Brightness, Z Comp = Depth Layers, Method = Classic): existing projects render as before. The six Z effects that gained Depth Source became `time`
effects (the frames hook asks for neighbouring frames only while the source is estimated; PiPL out-flags2 gain `AUTOMATIC_WIDE_TIME_INPUT`, Z Comp also
loses `PF_OutFlag_PIX_INDEPENDENT`) and, like MRD Depth Estimate and Z Defocus before them, send `PF_Cmd_UPDATE_PARAMS_UI` (the greyed-out Depth layer, the model status
in the popup's name): the same step Z Defocus took.

**Per frame of the 5-frame window** (the same window and weights as the classical temporal stage):

1. *Pack.* The working grid's cell colors (about 480 x 270 cells for any layer size) -> the network's 518 x 392 BGRA8 input. The grid is **fitted**
   (aspect kept) and the bars are filled: **mirrored** for the left / right bars of a portrait picture, **repeated edge cells** for the top / bottom bars of a
   landscape one (`kNetFitAuto`; measured below). Transparent cells show mid-gray and set no range.
2. *Predict.* The network, one prediction per window frame **on that frame's own cells** (not on the temporally averaged ones), so a frame is predicted once
   whatever window or effect asks for it: outputs are remembered by the 128-bit hash of the input picture (32 entries, about 13 MB), whichever order After Effects
   renders in. The result never depends on what was rendered before.
3. *Unpack and normalize.* The map is sampled back at the cell centers and each frame is rescaled by its own **robust range** (1st .. 99th percentile -> 0 .. 1,
   two-level integer histogram). The network's min-max normalization floats from picture to picture; its scale and shift cancel exactly in the robust range,
   and two outliers cannot set the range the way min and max do.
4. *Blend.* The normalized maps of the window frames are averaged per cell with the temporal stage's own weight (a triangle in time x the gate on the cell's own
   color difference to the centre frame), so noise and flicker average out and a moving object keeps its own frame's depth; a frame the network fails on is left out.
5. Stages 7 - 8 are the classical engine's, unchanged: the guided upsampling against the full-resolution picture (depth edges follow image edges), the
   Contrast / Gamma / Near Is export. On the GPU the plan reads the per-frame cells back, runs the network on the host and writes the near-ness grid back
   (`DepthGpuChainNeural`, about a millisecond of round trip; the rest stays on the device).

**Measured** (`build/tests/bench_depth_ai`, M4 Pro, the synthetic scenes of `tests/depth_scenes.h`; **the network was not trained on them and they were
built to satisfy the classical cues, so read them as indications**). Rank correlation with 1 / Z, all pixels / non-sky, classical -> AI (the shipped
layout and range):

| scene | Classic | AI |
|---|---|---|
| 480 x 270, single frame | 0.925 / 0.812 | 0.971 / 0.918 |
| 5 frames, camera moving 0.12 m a frame | 0.947 / 0.922 | 0.980 / 0.955 |
| the same picture upside down | **-0.916 / -0.796** | 0.953 / 0.919 |
| sensor noise 0.06 | 0.929 / 0.822 | 0.971 / 0.920 |
| low light (gain 0.15) | 0.915 / 0.789 | 0.970 / 0.922 |
| 1920 x 1080, single frame | 0.921 / 0.797 | 0.974 / 0.929 |
| 4:3 / 9:16 pictures | 0.948 / 0.899, 0.957 / 0.952 | 0.985 / 0.962, 0.995 / 0.998 |

Frame-to-frame change of the exported map (mean |d| of consecutive frames, 0.0039 = one level of 255; the true depth itself changes 0.0089 a frame when the
camera moves 0.1 m a frame, 0 when it is static): static camera with noise and +-3% flicker **0.0014 Classic, 0.0016 AI**; camera moving 0.1 m a frame
**0.0182 Classic, 0.0152 AI**. Without the temporal blend (Temporal Frames 0) the AI map changes 0.0023 on the static clip; with the window 0.0015.

Design choices, from the same table (`bench_depth_ai aspect` / `stability`):
- **Fit (aspect kept) vs stretch.** Fit wins on noisy and dark small frames (non-sky 0.920 vs 0.901 at 480 x 270 with noise 0.06, 0.922 vs 0.895 in low light);
  stretch wins on HD and moving frames (0.003 - 0.007: 0.932 vs 0.929 at 1080p, 0.962 vs 0.955 with the camera moving) and on the upside-down picture (0.940 vs 0.919).
  The mean over the eight 480-scale scenes of the table is the same (0.939 vs 0.936). Fit is the default: it is the more robust of the two to noise and it
  does not distort the picture.
- **Bars.** Mirroring all bars scored 0.01 - 0.04 lower non-sky than repeating them on the landscape scenes (synthetic: 0.918 vs 0.897 on the single frame, 0.920 vs 0.880 with
  noise 0.06), and on real landscape clips moved the left and bottom bands 1.1 - 3.6x further from the stretched layout's. Repeating the left / right bars of a portrait
  picture makes vertical streaks the network reads as a near object: on the 9:16 horse clip the depth rises along the picture's edge (mean difference to the stretched map
  in the 4% left / right bands 0.156 / 0.120 of the range, against 0.015 / 0.019 when mirrored). Hence `kNetFitAuto`: mirrored bars for a portrait picture, repeated for a landscape one.
- **Tiles.** Two overlapping square tiles merged on their overlap were worse than either (0.904 vs 0.918 on the single frame, two predictions a frame): not built.
- **One prediction per window frame vs one of the stabilized frame.** Equal accuracy; per-frame is steadier on a moving camera (0.0152 vs 0.0177) and its predictions
  are reused by the neighbours' windows.
- **A range shared by the window** instead of each frame's own changed nothing (0.0149 vs 0.0149: the per-image normalization cancels in each frame's own robust range)
  and was not kept. Percentile range 1..99 vs 0..100 vs 5..95: within 0.006.

**Speed** (M4 Pro, 1920 x 1080, a 5-frame window; `bench_depth_ai speed`, `smoke_depth_estimate` with `MRD_DEPTH_BENCH=1`). A prediction is 22 - 25 ms on the
Neural Engine. CPU path (software render): classical 118 ms; AI 192 ms for a window none of whose frames was predicted (model load 31 ms included), 76 ms when every
prediction is remembered, **102 ms for the next frame** (one new prediction). GPU path (the plug-in's: cells read back, network, near-ness written back, guided
upsampling on the device; wall clock): classical 14 ms; AI **223 ms first frame (model load 55 ms included), 43 ms repeated, 74 ms for the next frame**. **The
first model load in a process costs seconds with a cold Neural Engine compile cache: 6.5 s (the first run of a newly built executable, measured twice), 31 - 57 ms
once cached** (the cache is the operating system's; whether it survives an After Effects relaunch or a system update was not measured here).

**Real footage** (three clips from the machine, frames extracted with ffmpeg to a scratch folder, the originals untouched; `bench_depth_ai real`, no ground truth, so
only looked at): a beach shot under a canopy (1080p), the same canopy and a table (1080p), a horse in a meadow (portrait 1080 x 1920). Classic gives a top-to-bottom gradient
on the two beach shots (sky far, sand near; the canopy and the table are not found) and a soft mush on the horse; AI gets the canopy, its poles, the table, the bags and the
horse as near objects with edges that follow the picture. Where it falls short: thin poles crossing the horizon leave small rectangular halos (probably the 4-pixel working grid and the guided filter; not investigated), and the
AI map flickers more than the Classic one on real footage: frame-to-frame change 0.0020 vs 0.0017 (beach), 0.0032 vs 0.0014 (horse), 0.0052 vs 0.0010 (tent), with a window of
5 frames. Part of that is contrast (the Classic maps are soft gradients, the AI maps use the whole range, so the same relative uncertainty is a larger absolute change), part is
the network's own instability; 0.0052 is 1.3 levels of 255 a frame. Judge it in the host with the checks of docs/QA_CHECKLIST.md item 13.

**What it cannot do.** The map is relative (no scale: Focus Depth is a position on the 0 - 1 map, set by eye), it is rescaled by each frame's own robust range (a near object entering
the frame rescales everything else a little), it has no knowledge of the scene's motion beyond the temporal blend, thin structures are limited by the 4-pixel working grid and the
guided filter, the network sees 518 x 392 pixels, and its accuracy on footage is only indicated by the three clips above and by synthetic scenes it was not trained on. A scene cut inside the window
is handled by the temporal gate (differing cells do not average), not by detecting the cut. The compiled model is built by the machine's Xcode for its operating system: a newer
`.mlmodelc` may not load on an older macOS (run `tools/fetch_depth_model.sh` there).

**Where the model lives, and what happens without it.** The 50 MB model is **not embedded** in the ~300 plug-in bundles. The plug-ins look for
`DepthAnythingV2SmallF16.mlmodelc` in: `$MRD_DEPTH_MODEL_DIR` (when set, the only place: for tests and odd installs), else `<folder holding the .plugin>/Models/`, else
`~/Library/Application Support/Meridian/Models/`. The build compiles it once (`xcrun coremlcompiler compile`, `cmake/DepthModel.cmake`; from `-DMRD_DEPTH_MODEL_DIR=<folder>`,
`<source>/models` or the main checkout's `models/`, which is untracked) into `<build>/plugins/Models` and `mrd_install_plugins` copies that folder next to the bundles.
For a machine that only has the plug-ins, `tools/fetch_depth_model.sh` documents the source (huggingface.co/apple/coreml-depth-anything-v2-small, `DepthAnythingV2SmallF16.mlpackage`,
about 49.5 MB, SHA-256 of `weights/weight.bin` `fa60d9b6a155734f59029ebb882fd54e549bfaee3539c1a9cbd2cbbab64a0fed`), checks the hash, compiles and installs it (it downloads: it was
not run in this work). **While the model is missing or damaged an AI item renders the Classic estimate** (exactly: checked bit for bit, CPU and GPU), never an error or a black frame,
and the parameter's name says so ("Depth Source (AI model missing)", "(AI model failed)", "(no AI here)" off Apple); a missing model is looked for again after 2 s, a damaged one after 15 s.

**Threading.** After Effects renders frames on many threads in many Meridian plug-ins at once. There is **one model per process**: the engine is a heap object that hangs off
`[NSProcessInfo processInfo]` as an associated object under a layout-versioned key, so every Meridian plug-in in the process finds the one made by the first, and no plug-in has a
writable global (`tools/run_thread_safety.sh` passes with an unchanged allowlist). Loading and predicting are serialized by a mutex (the Neural Engine does one at a time anyway), the
remembered predictions have their own lock, and a thread that waits for the load waits at most the load.
