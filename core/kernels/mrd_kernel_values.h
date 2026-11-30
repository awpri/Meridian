// C++ mirrors of the GPU kernels' value-argument structs — the single place the
// kernel ABI is pinned. Field order and types MUST match the corresponding
// GF_KERNEL_FUNCTION value lists (KernelWrapper packs values as one struct
// buffer on Metal; CUDA/DX reuse the same order).
//
//   MrdBlurPassValues       <-> MrdBlurPass       (core/kernels/mrd_blur_pass.h)
//   MrdSharpenCombineValues <-> MrdSharpenCombine (effects/sharpen/kernels/sharpen.kernel)
#pragma once

namespace mrd {

struct MrdBlurPassValues {
    int srcPitch, dstPitch;
    int in16f;               // always 0 in AE (GPU worlds are BGRA128 32f)
    int srcW, srcH, dstW, dstH;
    int offX, offY;          // src coord of dst(0,0) for this pass
    int horiz, radius, filter, edge;
    float width;
    int covOff, covExtent;   // ORIGINAL source mapping along this pass's axis
                             // (Repeat's coverage window; the V pass samples the
                             // intermediate but windows against real src rows)
};

struct MrdSharpenCombineValues {
    int origPitch, blurPitch, dstPitch;
    int in16f;
    int dstW, dstH;
    int offX, offY;          // orig-world coord of dst(0,0)
    float amount;            // unsharp gain k: out = orig + k*(orig - blur)
};

// <-> MrdThreshold (effects/threshold/kernels/threshold.kernel)
struct MrdThresholdValues {
    int srcPitch, dstPitch;
    int in16f;
    int dstW, dstH;
    int offX, offY;          // src coord of dst(0,0)
    float level, softness;
    int invert;
};

// <-> MrdColorTune (effects/color_tune/kernels/color_tune.kernel)
struct MrdColorTuneValues {
    int srcPitch, dstPitch;
    int in16f;
    int dstW, dstH;
    int offX, offY;          // src coord of dst(0,0)
    float contrast, brightness;
    float cosSat, sinSat;    // hue rotation * saturation, computed host-side
};

// <-> MrdGlowExtract (effects/glow/kernels/glow.kernel)
struct MrdGlowExtractValues {
    int srcPitch, dstPitch;
    int in16f;
    int w, h;
    float threshold;
};

// <-> MrdGlowComp (effects/glow/kernels/glow.kernel)
struct MrdGlowCompValues {
    int srcPitch, glowPitch, dstPitch;
    int in16f;
    int dstW, dstH;
    int offX, offY;          // src coord of dst(0,0) — negative when output grew
    int srcW, srcH;          // bounds guard: outside, the source is empty
    float intensity;
    int mode;                // 1 Add, 2 Screen
};

// <-> MrdShadowMatte (effects/drop_shadow/kernels/drop_shadow.kernel)
struct MrdShadowMatteValues {
    int srcPitch, dstPitch;
    int in16f;
    int w, h;
};

// <-> MrdShadowComp (effects/drop_shadow/kernels/drop_shadow.kernel)
struct MrdShadowCompValues {
    int srcPitch, shadowPitch, dstPitch;
    int in16f;
    int dstW, dstH;
    int offX, offY;          // src coord of dst(0,0) — negative when output grew
    int srcW, srcH;          // bounds guard
    float opacity;
    int shadowOnly;
};

// <-> MrdFilmGrain (effects/film_grain/kernels/film_grain.kernel)
struct MrdFilmGrainValues {
    int srcPitch, dstPitch;
    int in16f;
    int dstW, dstH;
    int offX, offY;          // src coord of dst(0,0)
    float layerX0, layerY0;  // layer coords of dst(0,0) (frame-stable pattern)
    float invDsx, invDsy;    // render -> full-res coordinate scale
    float amount, size;
    int mono;
    int salt;                // uint bit pattern (seed*9973 + frame when animated)
};

// <-> MrdDissolve (effects/dissolve/kernels/dissolve.kernel)
struct MrdDissolveValues {
    int aPitch, bPitch, dstPitch;
    int in16f;
    int dstW, dstH;
    int aW, aH, bW, bH;      // bounds guards (result rect = union of inputs)
    int offAX, offAY;        // A coord of dst(0,0)
    int offBX, offBY;        // B coord of dst(0,0)
    int hasB;                // 0 = layer param disconnected (B = transparent)
    float mix;
};

// The wipe edge (mrd::WipeEdge: border band, glow, timing gradient, direction), flat, in exactly the order of
// MRD_WIPE_EDGE_VALUES (core/kernels/mrd_transition_support.h). Ends every wipe's values: inside
// MrdWipeValuesPrefix, and after MrdCircleWipeValues' / MrdLineWipeValues' own fields. All 4-byte scalars.
struct MrdWipeEdgeValues {
    int edgeActive, edgeSwap;
    float edgeReach;
    float gradAdd, gradDx, gradDy, gradMin, gradInvRange;
    float borderHalf, borderSoft, borderShift, borderOpacity;
    float borderR, borderG, borderB;
    float glowR, glowG, glowB;
    float glowInvWR, glowInvWG, glowInvWB;
    float noiseAmp, noiseCell, noisePhase;
};

// <-> MrdCircleWipe (effects/wipe_circle/kernels/wipe_circle.kernel)
struct MrdCircleWipeValues {
    int aPitch, bPitch, dstPitch;
    int in16f;
    int dstW, dstH;
    int aW, aH, bW, bH;
    int offAX, offAY;
    int offBX, offBY;
    int hasB;
    float layerX0, layerY0;  // layer coords of dst(0,0) (frame-relative field)
    float cx, cy, invMaxDist;
    float progress, softness;
    int invert;
    MrdWipeEdgeValues e;
};

// Standard prefix for every Tier-8 wipe kernel's value list (kernels list
// these fields flat, in exactly this order, before their shape extras).
// All members 4-byte scalars -> layout composes without padding.
struct MrdWipeValuesPrefix {
    int aPitch, bPitch, dstPitch;
    int in16f;
    int dstW, dstH;
    int aW, aH, bW, bH;
    int offAX, offAY, offBX, offBY;
    int hasB;
    float layerX0, layerY0;
    float progress, softness;
    int invert;
    MrdWipeEdgeValues e;
};

// <-> MrdRectWipe (effects/wipe_rect/kernels/wipe_rect.kernel)
struct MrdRectWipeValues {
    MrdWipeValuesPrefix p;
    float cx, cy, invHx, invHy;
};

// <-> MrdClockWipe (effects/wipe_clock/kernels/wipe_clock.kernel)
struct MrdClockWipeValues {
    MrdWipeValuesPrefix p;
    float cx, cy, startRad;
};

// <-> MrdRingsWipe (effects/wipe_rings/kernels/wipe_rings.kernel)
struct MrdRingsWipeValues {
    MrdWipeValuesPrefix p;
    float cx, cy, invMaxDist, rings;
};

// <-> MrdStripesWipe (effects/wipe_stripes/kernels/wipe_stripes.kernel)
struct MrdStripesWipeValues {
    MrdWipeValuesPrefix p;
    float dirX, dirY, projMin, invProjRange, stripes;
};

// <-> MrdCheckerWipe (effects/wipe_checker/kernels/wipe_checker.kernel)
struct MrdCheckerWipeValues {
    MrdWipeValuesPrefix p;
    float cell, invDsx, invDsy;
    int fill;                // 1 box bloom, 2 round bloom, 3 solid
};

// <-> MrdDotsWipe (effects/wipe_dots/kernels/wipe_dots.kernel)
struct MrdDotsWipeValues {
    MrdWipeValuesPrefix p;
    float cell, invDsx, invDsy;
};

// <-> MrdDiffuseWipe (effects/wipe_diffuse/kernels/wipe_diffuse.kernel)
struct MrdDiffuseWipeValues {
    MrdWipeValuesPrefix p;
    float invDsx, invDsy;
    int salt;                // uint bit pattern
};

// <-> MrdWedgeWipe (effects/wipe_wedge/kernels/wipe_wedge.kernel)
struct MrdWedgeWipeValues {
    MrdWipeValuesPrefix p;
    float cx, cy, startRad;
};

// <-> MrdStarWipe (effects/wipe_star/kernels/wipe_star.kernel)
struct MrdStarWipeValues {
    MrdWipeValuesPrefix p;
    float cx, cy, invMaxDist, points, depth, rotRad, sharp;
};

// <-> MrdMultiWedgeWipe (effects/wipe_wedge2 + wipe_wedge4 kernels)
struct MrdMultiWedgeWipeValues {
    MrdWipeValuesPrefix p;
    float cx, cy, startRad, count;
};

// <-> MrdTilesWipe (effects/wipe_tiles/kernels/wipe_tiles.kernel)
struct MrdTilesWipeValues {
    MrdWipeValuesPrefix p;
    float cell, invDsx, invDsy, invDiag;
    int fill;                // 1 box bloom, 2 round bloom, 3 solid
};

// <-> MrdPointillizeWipe (effects/wipe_pointillize/kernels/wipe_pointillize.kernel)
struct MrdPointillizeWipeValues {
    MrdWipeValuesPrefix p;
    float cell, invDsx, invDsy;
    int salt;
    int anim;                // 1 grow in order, 2 pop in order, 3 grow together
    int shape;               // 1 round, 2 square, 3 diamond
};

// <-> MrdFbmWipe (wipe_plasma / wipe_cloud / wipe_blob / wipe_flux kernels —
// the four FBM organic wipes embed byte-identical copies of one kernel body)
struct MrdFbmWipeValues {
    MrdWipeValuesPrefix p;
    float scale;
    int octaves;
    float distort;
    int salt;                // uint bit pattern
    float invDsx, invDsy;
};

// <-> MrdCellularWipe (wipe_cellular + wipe_bubble kernels — shared body)
struct MrdCellularWipeValues {
    MrdWipeValuesPrefix p;
    float cell;
    int salt;                // uint bit pattern
    int mode;                // 1 = F1 discs (Bubble), 2 = edge walls (Cellular)
    int metric;              // 1 round, 2 square, 3 diamond cells
    float invDsx, invDsy;
};

// <-> MrdWeaveWipe (effects/wipe_weave/kernels/wipe_weave.kernel)
struct MrdWeaveWipeValues {
    MrdWipeValuesPrefix p;
    float band, invDsx, invDsy;
    float cosR, sinR, cx, cy;
    float xMin, invXRange, yMin, invYRange;
};

// <-> MrdMoireWipe (effects/wipe_moire/kernels/wipe_moire.kernel)
struct MrdMoireWipeValues {
    MrdWipeValuesPrefix p;
    float c1x, c1y, c2x, c2y, freq, invMaxDist;
};

// <-> MrdLineWipe (effects/wipe_line/kernels/wipe_line.kernel)
struct MrdLineWipeValues {
    int aPitch, bPitch, dstPitch;
    int in16f;
    int dstW, dstH;
    int aW, aH, bW, bH;
    int offAX, offAY;
    int offBX, offBY;
    int hasB;
    float layerX0, layerY0;  // layer coords of dst(0,0) (frame-relative field)
    float dirX, dirY;        // unit travel direction
    float projMin, invProjRange;
    float progress, softness;
    int invert;
    MrdWipeEdgeValues e;
};

// <-> MrdEdgeTrace (effects/edge_trace/kernels/edge_trace.kernel)
struct MrdEdgeTraceValues {
    int srcPitch, dstPitch;
    int in16f;
    int srcW, srcH, dstW, dstH;
    int offX, offY;          // src coord of dst(0,0)
    float strength;
    int mode;                // 1 WhiteOnBlack, 2 BlackOnWhite, 3 OverSource
};

// <-> MrdMosaic (effects/mosaic/kernels/mosaic.kernel)
struct MrdMosaicValues {
    int srcPitch, dstPitch;
    int in16f;
    int srcW, srcH, dstW, dstH;
    int offX, offY;          // src coord of dst(0,0)
    float layerX0, layerY0;  // layer coords of dst(0,0)
    float invDsx, invDsy;    // render -> full-res coordinate scale
    float cell;              // cell size in FULL-RES pixels
};

// <-> MrdGradientRadial (effects/gradient_radial/kernels/gradient_radial.kernel)
struct MrdGradientRadialValues {
    int srcPitch, dstPitch;
    int in16f;
    int dstW, dstH;
    int offX, offY;          // src coord of dst(0,0)
    float layerX0, layerY0;  // layer coords of dst(0,0) (frame-relative field)
    float cx, cy, invRadius;
    float innerR, innerG, innerB;
    float outerR, outerG, outerB;
    int falloff;             // 1 Smooth, 2 Linear
    float blend;
};

// <-> MrdVignette (effects/vignette/kernels/vignette.kernel)
struct MrdVignetteValues {
    int srcPitch, dstPitch;
    int in16f;
    int dstW, dstH;
    int offX, offY;          // src coord of dst(0,0)
    float layerX0, layerY0;  // layer coords of dst(0,0) (frame-relative field)
    float cx, cy, invRx, invRy;
    float inner, outer, amount;
    float exponent;          // superellipse p (Roundness, v1.1)
};

// ---- Tier-8 batch 7 (content/motion transitions; mrd/transition_x.h) ----
// Each reuses the wipe prefix (softness/invert unused where noted).

// <-> MrdLumaDissolve (effects/luma_dissolve/kernels/luma_dissolve.kernel)
struct MrdLumaDissolveValues {
    MrdWipeValuesPrefix p;
    int source;              // 1 From, 2 To, 3 both
};

// <-> MrdStaticDissolve (effects/static_dissolve/kernels/static_dissolve.kernel)
struct MrdStaticDissolveValues {
    MrdWipeValuesPrefix p;
    int style;               // 1 pixel static, 2 speckle
    float size;              // full-res px
    int salt, staticSalt;    // uint bit patterns
    float staticAmount;      // already scaled by the through-envelope
    float invDsx, invDsy;
};

// <-> MrdDiffuseDissolve (effects/diffuse_dissolve/kernels/diffuse_dissolve.kernel)
// Prefix softness/invert unused (plain crossfade at progress).
struct MrdDiffuseDissolveValues {
    MrdWipeValuesPrefix p;
    float amountX, amountY;  // render px
    int salt;
    float invDsx, invDsy;
};

// <-> MrdTileScatter (effects/tile_scatter/kernels/tile_scatter.kernel)
// Prefix softness/invert unused.
struct MrdTileScatterValues {
    MrdWipeValuesPrefix p;
    float tile, spread, shrink;
    int salt;
    float dsx, dsy;
};


// ---- Tier-3 warp engine (mrd/warp.h, mrd_warp_device.h) ----
// Standard prefix for every warp kernel's value list (MRD_WARP_VALUES_PREFIX).
struct MrdWarpValuesPrefix {
    int srcPitch, dstPitch, in16f;
    int srcW, srcH, dstW, dstH;
    float layerX0, layerY0, srcX0, srcY0;
    int edge, ss;
};

// <-> MrdTransformWarp
struct MrdTransformWarpValues {
    MrdWarpValuesPrefix p;
    float ax, ay, px, py, m00, m01, m10, m11;
};

// <-> MrdVortexWarp
struct MrdVortexWarpValues {
    MrdWarpValuesPrefix p;
    float cx, cy, invRadius, twist, offset;
};

// <-> MrdWavesWarp (count 1 = Waves, 2 = Waves 2; set-2 fields ignored at 1)
struct MrdWavesWarpValues {
    MrdWarpValuesPrefix p;
    int count;
    float dx0, dy0, nx0, ny0, k0, phase0, amp0;
    float dx1, dy1, nx1, ny1, k1, phase1, amp1;
    float invDsx, invDsy;
};

// <-> MrdPuddleWarp
struct MrdPuddleWarpValues {
    MrdWarpValuesPrefix p;
    float cx, cy, invDsx, invDsy, dsx, dsy;
    float amp, k, phase, rIn, softIn, rOut, softOut;
};

// <-> MrdFisheyeWarp
struct MrdFisheyeWarpValues {
    MrdWarpValuesPrefix p;
    float cx, cy, invRadius, expo;
};

// <-> MrdMagnifyWarp
struct MrdMagnifyWarpValues {
    MrdWarpValuesPrefix p;
    float cx, cy, invRx, invRy, invMag, soft;
};

// <-> MrdPolarWarp
struct MrdPolarWarpValues {
    MrdWarpValuesPrefix p;
    int mode;
    float cx, cy, rIn, rOut, angle, repeats, fw, fh;
};

// <-> MrdHomographyWarp (Corner Pin, Perspective)
struct MrdHomographyWarpValues {
    MrdWarpValuesPrefix p;
    float h0, h1, h2, h3, h4, h5, h6, h7, h8;
};

// <-> MrdBubbleWarp (count 1 = Bubble Warp, 2 = Bubble Warp 2)
struct MrdBubbleWarpValues {
    MrdWarpValuesPrefix p;
    int count;
    float cell0, amp0, shx0, shy0;
    int oct0, salt0;
    float cell1, amp1, shx1, shy1;
    int oct1, salt1;
    float invDsx, invDsy, dsx, dsy;
};

// <-> MrdEdgeStretch
struct MrdEdgeStretchValues {
    MrdWarpValuesPrefix p;
    int vertical;
    float extent, halfOut, halfSrc;
};

// <-> MrdDropsWarp
struct MrdDropsWarpValues {
    MrdWarpValuesPrefix p;
    int count;
    float cx0, cx1, cx2, cx3, cx4, cx5, cy0, cy1, cy2, cy3, cy4, cy5;
    float amp0, amp1, amp2, amp3, amp4, amp5, ph0, ph1, ph2, ph3, ph4, ph5;
    float k, decay, invDsx, invDsy, dsx, dsy;
};
struct MrdDropsWarpTValues {  // MrdDropsWarpTracked: + the Centers-layer threshold
    MrdDropsWarpValues d;
    float thrC, denC;
};

// <-> MrdMirrorWarp
struct MrdMirrorWarpValues {
    MrdWarpValuesPrefix p;
    float px, py, cs, sn, side, stretch, amp, k, phase, growth, invDs, ds;
};

// <-> MrdTileScramble
struct MrdTileScrambleValues {
    MrdWarpValuesPrefix p;
    float tw, th, amount;
    int flip, salt;
    float invDsx, invDsy, dsx, dsy;
};

// <-> MrdChromaWarp
struct MrdChromaWarpValues {
    MrdWarpValuesPrefix p;
    int bands;
    float cx, cy, s0, s1, r0, r1, normR, normG, normB;
};

// <-> MrdPuffWarp
struct MrdPuffWarpValues {
    MrdWarpValuesPrefix p;
    float amountX, amountY, dist;
};

// <-> MrdKaleido (all six kaleidoscopes; mode picks the fold)
struct MrdKaleidoValues {
    MrdWarpValuesPrefix p;
    int mode;
    float cx, cy, size, mcos, msin, slices, inX, inY, m00, m01, m10, m11, fw, fh;
};

// <-> MrdFlyEye (rect / hex / circles)
struct MrdFlyEyeValues {
    MrdWarpValuesPrefix p;
    int mode;
    float cx, cy, cw, ch, invZoom, follow, inX, inY, radius;
    int background;
};

// <-> MrdColorOp (every color-op effect; MRD_COLOROP_VALUES in
// core/kernels/mrd_colorops_device.h)
struct MrdColorOpValues {
    int srcPitch, dstPitch, in16f, dstW, dstH, offX, offY;
    float layerX0, layerY0, invDsx, invDsy;
    int op, i0, i1, i2, i3, salt;
    float p[16];
};

// <-> MrdTexture (every procedural texture; MRD_TEXTURE_VALUES in
// core/kernels/mrd_texture_device.h)
struct MrdTextureValues {
    int srcPitch, dstPitch, in16f, dstW, dstH, offX, offY;
    float layerX0, layerY0, invDsx, invDsy;
    int kind;
    float cell;
    int octaves;
    float shx, shy, evo;
    int salt;
    float k[12];
    int colorMode;
    float c0r, c0g, c0b, c1r, c1g, c1b, psyCycles, psyPhase;
    int blend;
    float opacity;
    int fill;
};

// <-> MrdGather (every gather-filter effect; MRD_GATHER_VALUES in
// core/kernels/mrd_gather_device.h)
struct MrdGatherValues {
    int srcPitch, dstPitch, in16f, srcW, srcH, dstW, dstH, offX, offY;
    float layerX0, layerY0, invDsx, invDsy;
    int edge, op, i0, i1, i2, i3, salt;
    float p[32];
};

// <-> MrdSparklesMatte (MRD_SPARKLESMATTE_VALUES in core/kernels/mrd_gather_device.h)
struct MrdSparklesMatteValues {
    MrdGatherValues g;
    int mPitch, mW, mH, mchan, mOffX, mOffY;
};

// <-> MrdEdgeRaysMatte (MRD_RAYSMATTE_VALUES in core/kernels/mrd_raysmatte_device.h)
struct MrdRaysMatteValues {
    MrdGatherValues g;
    int mPitch, mW, mH, mtype;
    float mx0, my0;
};

// <-> MrdChanBlurH / MrdChanBlurV (per-channel separable blurs;
// MRD_CHANBLUR_VALUES in core/kernels/mrd_chanblur_device.h)
struct MrdChanBlurValues {
    int srcPitch, auxPitch, dstPitch, in16f, srcW, srcH, auxW, auxH, dstW, dstH;
    int offX, offY, auxOffX, auxOffY;
    int radius, filter, edge, pre, post, combine;
    float w0, w1, w2, w3;
    float q0, q1, q2, q3, q4;
};

// <-> MrdGlowExtract / MrdGlowBlurV / MrdGlowComposite (glow family;
// MRD_GLOWX/V/C_VALUES in core/kernels/mrd_glowfx_device.h). The H pass is
// MrdChanBlurH with MrdChanBlurValues.
struct MrdGlowXValues {
    int srcPitch, dstPitch, in16f, srcW, srcH, dstW, dstH, offX, offY, rx, ry, extract;
    float e0, e1, e2, e3, e4, e5, e6;
};
struct MrdGlowVValues {
    int tPitch, accPitch, dstPitch, in16f, dstW, dstH, ry, radius, filter;
    float w0, w1, w2, w3, g;
    int first;
};
struct MrdGlowPyrValues {  // MrdGlowDown / MrdGlowUp
    int srcPitch, auxPitch, dstPitch, in16f, srcW, srcH, dstW, dstH;
    int f, bx0, by0, ex0, ey0;
    float layerX0, layerY0, g;
    int first;
};
struct MrdGlowCValues {
    int srcPitch, accPitch, dstPitch, in16f, srcW, srcH, dstW, dstH, offX, offY, composite;
    float c0, c1, c2, c3, c4, c5, c6, c7, c8, c9, c11;
    float layerX0, layerY0, invDsx, invDsy;
    int salt;
};
struct MrdGlowZValues {  // MrdGlowZSlice (depth slices, Z glow)
    int ePitch, zPitch, dstPitch, in16f, zW, zH, dstW, dstH, offX, offY, invert, layers, slice;
    float znear, zfar;
};
struct MrdGlowFlValues {  // MrdGlowFlashBack / MrdGlowFlashMix / MrdGlowFlashBase (edge flash)
    int srcPitch, backPitch, accPitch, ePitch, sPitch, in16f, srcW, srcH, backW, backH, ew, eh, dstW, dstH;
    int offX, offY, offBX, offBY, rx, ry, hasBack, extract;
    float e0, e1, e2, e3, e4, e5, e6;
};
// <-> MrdStabSad / MrdStabPick / MrdStabFit / MrdStabApply (stabilization
// v1 / v2; core/kernels/mrd_stab_device.h).
struct MrdStabValues {
    int curPitch, frmPitch, sadPitch, dPitch, in16f, curW, curH, frmW, frmH, r, gx, gy, lw, lh, cx0, cy0, fx0, fy0;
    int subpixel, k, valid;
    int regions, q, i0, i1, j0, j1;  // v2: 4 quarter tables; q -1 the whole grid; the LK grid range
    int preset, sigCheck, sigLo, sigHi;  // Analyzed: a path is given; check the frame against the signature (8 bytes, LE)
    float wt;
};
// <-> MrdNightSky (the night sky; MRD_NIGHTSKY_VALUES in core/kernels/mrd_nightsky_device.h).
struct MrdNightSkyValues {
    int srcPitch, dstPitch, in16f, dstW, dstH, offX, offY, fisheye, hide, mode, salt;
    float layerX0, layerY0;
    float m[9], u[3], upc[3];
    float focal, cx, cy, reach, magLimit, brightness, size, color, twinkle, tau, extinction;
    float sky[3], glow[3], glowAmount, glowHeight, ground[3];
};
// <-> MrdFlowDown / Coarse / Refine / Smooth / Field (the block-matching motion field;
// MRD_FLOW_VALUES in core/kernels/mrd_flow_device.h). One struct for all five.
struct MrdFlowValues {
    int pitch0, pitch1, pitchC, pitchV, pitchO, in16f, w0, h0, w1, h1, cw, ch, nbx, nby, block, cr, lwI, lhI;
    int wx0, wy0, wx1, wy1, dstW, dstH;
    float layerX0, layerY0;
};
// <-> MrdDepth* (the depth estimation engine; MRD_DEPTH_VALUES in core/kernels/mrd_depth_device.h,
// kernels in core/kernels/mrd_depth_kernels.h). One struct for every depth kernel; p0..p3 are the
// pitches of the dispatch's worlds in kernel order, the rest is shared (see the header's world layouts).
struct MrdDepthValues {
    int p0, p1, p2, p3, in16f, wc, hc, cell, lwI, lhI, fw, fh, wx, wy, nbx, nby;
    int isCur, first, last, gr, show, nearIsWhite, dstW, dstH, offX, offY, srcW, srcH;
    float wt, tsigma, prior, atmosphere, sharpness, parallax, horizon, edge, contrast, gamma, layerX0, layerY0;
};
// <-> MrdLookFuse (the look engine; MRD_LOOK_VALUES in core/kernels/mrd_looks_device.h).
struct MrdLookValues {
    int srcPitch, dstPitch, in16f, dstW, dstH, offX, offY, active, hostTf, lutTf, convert;
    int look[3];
    float mix[3], amount;
    float toLut[9], toHost[9];
};
struct MrdStabFitValues {
    int in16f, n, regions, gx, gy, lw, lh, r;
    int preset, sigCheck, sigLo, sigHi;  // as MrdStabValues
    float curWt, amount, maxCorr;
    float pmx, pmy, pa, pb;              // the analysed path (render px; the turn as mrd::StabPathTurn), when preset
};
struct MrdStabSigValues {  // MrdStabSig: the current frame's 16 signature codes -> the G world
    int curPitch, in16f, curW, curH, lw, lh, cx0, cy0;
};
struct MrdStabApplyValues {
    int curPitch, dstPitch, in16f, curW, curH, dstW, dstH, edge, lw, lh, cx0, cy0;
    float zoom, layerX0, layerY0;
};
// <-> MrdZMask / MrdZComp (depth compositing; core/kernels/mrd_zcomp_device.h).
struct MrdZCompValues {
    int aPitch, bPitch, daPitch, dbPitch, mPitch, dstPitch, in16f, aW, aH, bW, bH, daW, daH, dbW, dbH, dstW, dstH;
    int offX, offY, offBX, offBY, offDaX, offDaY, offDbX, offDbY, hasB, hasDa, hasDb, invert, show;
    float offset, soft;
};
// <-> MrdHotspot / MrdGatherTracked (hotspot finder + the tracked gather;
// core/kernels/mrd_hotspot_device.h).
struct MrdHotspotValues {
    int srcPitch, tPitch, in16f, srcW, srcH, lw, lh, gx, gy, box, cx0, cy0;
};
struct MrdGatherTValues {
    MrdGatherValues g;  // MRD_GATHER_VALUES, then:
    float trackOffX, trackOffY, minB;
};
struct MrdHotspotsValues {  // MrdHotspots: up to n spots, sep grid cells apart
    MrdHotspotValues h;
    int n, sep;
};
struct MrdGatherTMValues {  // MrdGatherTrackedMulti: flares on `spots` spots
    MrdGatherTValues t;
    int spots;
};
// <-> MrdZapFanPoints / MrdZapFan (zap fan; core/kernels/mrd_zapfan_device.h).
struct MrdZapFanValues {
    int srcPitch, objPitch, pPitch, dstPitch, in16f, srcW, srcH, objW, objH, dstW, dstH, offX, offY, ox0, oy0;
    int hasObj, mode, n, useLuma, blur, gx, gy, lw, lh, oct, only, show, salt;
    float thr, px, py, len, spread, amp, cell, tau, gain, wc, wg, ci, gi, colR, colG, colB, layerX0, layerY0;
};
// <-> MrdFreeLens (free lens; core/kernels/mrd_freelens_device.h).
struct MrdFreeLensValues {
    int srcPitch, dstPitch, in16f, srcW, srcH, dstW, dstH, offX, offY, only;
    int ek[6][2];            // per element: kind, sides
    float lx, ly, px, py, bright, layerX0, layerY0;
    float ef[6][9];          // per element: pos, size, soft, inten, r, g, b, rot, disp
};
// <-> MrdGradStops (MRD Gradient Stops; core/kernels/mrd_gradstops_device.h): 13 ints,
// 8 floats, then the 16 stops' {pos, r, g, b, a} (101 four-byte values, no padding).
struct MrdGradStopsValues {
    int srcPitch, dstPitch, in16f, srcW, srcH, dstW, dstH, offX, offY;
    int shape, repeat, smooth, n;
    float layerX0, layerY0, sx, sy, ex, ey, opacity, dither;
    float st[16][5];
};
static_assert(sizeof(MrdGradStopsValues) == 101 * 4, "MrdGradStopsValues must match MRD_GRADSTOPS_VALUES");

// <-> MrdInfillInit / Down / Top / Up / Final (spatial infill;
// core/kernels/mrd_infill_device.h). Worlds a..d per pass.
struct MrdInfillValues {
    int aPitch, bPitch, cPitch, dPitch, in16f, aW, aH, bW, bH;
    int w0, h0, w1, h1;  // this level; the other (child for down, parent for up / final)
    int dstW, dstH, sx0, sy0, mx0, my0, hasMatte, fillAlpha, useAlpha, invert, expand, show;
    float thr, soft, layerX0, layerY0;
};
// <-> MrdCellAvgCells / MrdCellAvg (averaged-cell mosaic; core/kernels/mrd_cellavg_device.h).
struct MrdCellAvgValues {
    int srcPitch, cPitch, dstPitch, in16f, srcW, srcH, dstW, dstH, cw, ch, kx0, ky0, lx0, ly0, sx0, sy0;
    float cell, invDsx, invDsy;
};
// <-> MrdBeautyMatte (effects/beauty: the Matte mixed over the relief result).
struct MrdBeautyMatteValues {
    int srcPitch, mPitch, dstPitch, in16f, srcW, srcH, mW, mH, dstW, dstH, offX, offY, mOffX, mOffY, useAlpha, show;
};

// <-> MrdLight3D (normal-map relighting; MRD_LIGHT3D_VALUES in core/kernels/mrd_light3d_device.h).
struct MrdLight3DValues {
    int srcPitch, nPitch, dstPitch, in16f, srcW, srcH, nW, nH, dstW, dstH, offX, offY, nOffX, nOffY, hasN, nlights;
    int yUp, showNormals;
    float layerX0, layerY0;
    float l[4][3];  // light positions x, y, z (render px)
    float c[4][3];  // light colors x intensity
    float amb[3];
    float kd, ks, shin, falloff;
};

// <-> MrdRackComp (effects/rack_defocus_comp: foreground over middle over background).
struct MrdRackCompValues {
    int pitch, mPitch, fPitch, dstPitch, in16f, dstW, dstH, hasB, hasM, hasF;
};

// <-> MrdFilmRollComp (effects/film_roll: the roll composed into the damage plane).
struct MrdFilmRollValues {
    int aPitch, bPitch, sPitch, in16f, aW, aH, bW, bH, sW, sH, hasB, margin;
    float layerX0, layerY0, ax0, ay0, bx0, by0, h, line, offset, lr, lg, lb;
};

// <-> MrdFilmDissolve (effects/film_dissolve: a gamma-domain crossfade).
struct MrdFilmDissolveValues {
    int aPitch, bPitch, dstPitch, in16f, aW, aH, bW, bH, dstW, dstH, offAX, offAY, offBX, offBY, hasB;
    float mix, gamma;
};

// <-> MrdBlend (two-layer blend engine; core/kernels/mrd_blend_device.h).
struct MrdBlendValues {
    int aPitch, bPitch, dstPitch, in16f, dstW, dstH, aW, aH, bW, bH, offAX, offAY, offBX, offBY, hasB;
    int mode, kind, swap;
    float opacity;
    int useConst;
    float k0, k1, k2;
    int adjust;
    float dA0, dA1, dA2, lA0, lA1, lA2, satA, dB0, dB1, dB2, lB0, lB1, lB2, satB;
};

// <-> MrdMotion (motion-transition engine; core/kernels/mrd_motion_device.h
// MRD_MOTION_VALUES). ka/kb = the A/B key maps, 4 keys x 9 (row-major).
struct MrdMotionValues {
    int aPitch, bPitch, dstPitch, in16f, dstW, dstH, aW, aH, bW, bH, offAX, offAY, offBX, offBY, hasB;
    float layerX0, layerY0, lw, lh;
    int mode, comp, samples, statics, ease, i0, i1, salt;
    float mix, splitX, splitY;
    float ka[36];
    float kb[36];
    float p[16];
};

// <-> MrdConvolvePrep / MrdConvolve (kernel-layer convolution;
// core/kernels/mrd_convolve_device.h MRD_CONVOLVE_VALUES).
struct MrdConvolveValues {
    int aPitch, kPitch, wPitch, dstPitch, in16f, aW, aH, kW, kH, dstW, dstH, offX, offY, hasK, r, kind, invert;
    float gamma, gain, mix;
};

// <-> MrdTimeInit / MrdTimeStep / MrdTimeFinal (time engine;
// core/kernels/mrd_time_device.h MRD_TIME_VALUES). One struct per pass.
struct MrdTimeValues {
    int curPitch, frmPitch, auxPitch, accPitch, outPitch, in16f, curW, curH, frmW, frmH, auxW, auxH;
    int dstW, dstH, offX, offY, fOffX, fOffY, aOffX, aOffY, hasFrame, hasAux, op, selMode, affine, outMode;
    int lensOn, bubN;  // MRD Feedback Bubble / Distort (mrd::TimeFrame lens / bub)
    float w0, w1, w2, w3, m0, m1, m2, m3, m4, m5, sel, worldX0, worldY0, layerX0, layerY0, lh;
    float curWt, norm, mix, selScale, selBias, thr, soft, tintR, tintG, tintB;
    float lens, bub, bubCx, bubCy, bubR;
};

// <-> MrdTimeGrid / MrdTimeGainApply (time engine's deflicker path;
// core/kernels/mrd_time_device.h MRD_TIMEGAIN_VALUES). One struct per pass.
struct MrdTimeGainValues {
    int imgPitch, accPitch, curPitch, outPitch, in16f, imgW, imgH, curW, curH, dstW, dstH, offX, offY;
    int gx, gy, init, hasImg, perChannel;
    float worldX0, worldY0, lw, lh, layerX0, layerY0, w, norm, gMin, gMax, strength;
    int mPitch, mW, mH, mMode;  // matte (MrdTimeGrid; mMode 0 none, 1 luma, 2 alpha)
    float mX0, mY0;             // layer coord of the matte's (0,0)
};

// <-> MrdReliefH / MrdReliefV / MrdReliefComposite (relief engine;
// core/kernels/mrd_relief_device.h MRD_RELIEF*_VALUES).
struct MrdReliefHValues {
    int srcPitch, dstPitch, in16f, srcW, srcH, dstW, dstH, offX, offY, radius;
    float width, range;
    int lensNoise;
    float lx0, ly0, invDsx, invDsy, noiseCell;
    int noiseSalt, noiseOct;
    float noiseEvo;
    int planeHold;  // 1: past the bumps' edge the edge pixel repeats (ReliefArgs::plane_hold)
};

struct MrdReliefVValues {
    int srcPitch, dstPitch, in16f, dstW, dstH, radius;
    float width, range;
};

struct MrdReliefCValues {
    int hPitch, hW, hH, bd, srcPitch, dstPitch, in16f, srcW, srcH, dstW, dstH, offX, offY, mode, gray;
    float gx, gy, lx, ly, lz, hx, hy, hz, ambient, ks, shin, specFlat, sr, sg, sb, disp, kr, kg, kb;
    int samples;
    float layerX0, layerY0, cell, cs0, cs1, cs2, cs3, sn0, sn1, sn2, sn3;
    int screens;
    float ir, ig, ib, pr, pg, pb, ringX, ringY;
    float lo0, lo1, lo2, lo3, hi0, hi1, hi2, hi3, lw, strokeLen, jitter;
    int salt;
    float edgeGain, edgeThr, edgeSoft;
    int levels;
    float posterSoft;
    int edgeKind;
    float edgePow, hue;
    int edgeAdd, matteLuma, matteInvert, matteMultiply, showMatte, fogKind, depthInvert;
    float fogNear, fogFar, fogDensity, fogAmount;
    int zkind, zblades, zshow;
    float zfocus, zdof, zrange, zmax, zrot, zgamma;
    float amtL, amtC, skinCb, skinCr, skinRange, bright, warmth;
    int nlights;
    float l0x, l0y, l0z, l1x, l1y, l1z, c0r, c0g, c0b, c1r, c1g, c1b, lfall;
};

}  // namespace mrd
