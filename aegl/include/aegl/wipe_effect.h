// Effect-side helpers for wipe transitions: the shared decode/dispatch
// plumbing every Tier-8 shape uses, so each wipe's render.cpp and gpu.cpp is
// just its field-specific parameters. Pairs with mrd::WipeCommon (CPU) and
// MrdWipeValuesPrefix (GPU ABI, core/kernels/mrd_kernel_values.h).
#pragma once

#include <cmath>

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/transition.h"
#include "mrd_kernel_values.h"

namespace aegl {

inline void FillWipeCommon(mrd::WipeCommon& c, const Recipe& rec, double progress_pct,
                           double softness_pct, bool invert) {
    c.progress = (float)progress_pct / 100.f;
    c.softness = (float)softness_pct / 100.f;
    c.invert = invert;
    c.layer_x0 = (float)rec.out_rect.left;
    c.layer_y0 = (float)rec.out_rect.top;
}

// Layer frame dims in render space (frame-relative fields), ROI fallback.
inline void WipeLayerDims(const Recipe& rec, float* w, float* h) {
    *w = (float)rec.ref_width * rec.dsx;
    *h = (float)rec.ref_height * rec.dsy;
    if (*w < 1.f || *h < 1.f) {
        *w = (float)(rec.in_rect.right - rec.in_rect.left);
        *h = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
}

// ---- The wipe edge block (manifest params with the reserved ids below; tools/gen.py emits their AE indices as
// `kWipeEdgeIdx` in effect_gen.h, in THIS order, 0 = the effect has no such param). Order pinned by
// tools/test_gen_rules.py against tools/gen.py's WIPE_EDGE_IDS.
enum WipeEdgeSlot : int {
    kWE_Dir,            // transition_dir   popup: 1 this layer -> Transition To, 2 Transition To -> this layer
    kWE_Auto,           // auto_transition  checkbox: progress runs 0 -> 100% over the layer's first..last frame
    kWE_GradAdd,        // grad_add         float 0..10: timing gradient
    kWE_GradAngle,      // grad_angle       angle: its direction (Line Wipe's convention: 0 down, 90 left -> right)
    kWE_BorderWidth,    // border_width     float %: band width (field units x 100)
    kWE_BorderColor,    // border_color     color
    kWE_BorderOpacity,  // border_opacity   float %
    kWE_BorderSoftness, // border_softness  float %
    kWE_BorderShift,    // border_shift     float %: + ahead of the edge, - behind it
    kWE_GlowAmount,     // glow_amount      float: brightness (0 = no glow)
    kWE_GlowWidth,      // glow_width       float %
    kWE_GlowWidthR,     // glow_width_r     float: red width scale
    kWE_GlowWidthG,     // glow_width_g     float
    kWE_GlowWidthB,     // glow_width_b     float
    kWE_GlowColor,      // glow_color       color
    kWE_GlowNoise,      // glow_noise       float: modulation depth
    kWE_GlowNoiseFreq,  // glow_noise_freq  float: noise cycles over the layer height
    kWE_GlowNoiseSpeed, // glow_noise_speed float: boil rate (per second)
    kWipeEdgeSlots
};

// Auto transition: 0 on the layer's first frame, 1 on its last. With the layer's trimmed span (Recipe::span_*, read in
// PreRender) that is its in point to its last frame before the out point; without it (a host with no AEGP layer
// suite, or the query failed), the whole layer as in_data's current / total time give it. A time-reversed layer
// (negative time_step: layer time runs backwards in the comp) still runs this layer -> Transition To in comp order
// (in-host 2026-11-06).
inline float WipeAutoProgress(const Recipe& rec) {
    double p, snap = 1e-6;
    if (rec.span_known && rec.time_scale) {
        const double frame = std::fabs((double)rec.time_step / (double)rec.time_scale);
        const double len = rec.span_dur_sec - frame;  // in point .. the last frame's start
        if (len <= 1e-9) return 0.f;
        p = (rec.time_sec - rec.span_in_sec) / len;
        // The in point and the frame times need not line up (a time-reversed layer sits 1/3000 s off the frame grid,
        // in-host 2026-11-06), and their time scales differ: within half a frame of an end IS that end, so the first
        // and last frames are exactly one layer.
        snap = 0.5 * frame / len;
    } else {
        const long total = rec.total_frames < 0 ? -(long)rec.total_frames : (long)rec.total_frames;
        const long frame = rec.frame < 0 ? -(long)rec.frame : (long)rec.frame;
        if (total <= 1) return 0.f;
        p = (double)frame / (double)(total - 1);
    }
    if (rec.time_step < 0) p = 1.0 - p;
    if (p < snap) return 0.f;
    if (p > 1.0 - snap) return 1.f;
    return (float)p;
}

// Reads the edge block into `e` and, with Auto Transition on, replaces `*progress` (0..1). layer_w / layer_h: the
// layer frame in render space (WipeLayerDims). Nothing set leaves `e` at its defaults: the wipe as before.
inline void FillWipeEdge(const Recipe& rec, const int (&idx)[kWipeEdgeSlots], float layer_w, float layer_h,
                         float* progress, mrd::WipeEdge* e) {
    auto has = [&](int slot) { return idx[slot] > 0 && idx[slot] < Recipe::kMaxParams; };
    auto val = [&](int slot, double dflt) { return has(slot) ? rec.v[idx[slot]] : dflt; };
    *e = mrd::WipeEdge{};
    if (has(kWE_Auto) && val(kWE_Auto, 0.0) != 0.0) *progress = WipeAutoProgress(rec);
    e->swap = (has(kWE_Dir) && (int)val(kWE_Dir, 1.0) == 2) ? 1 : 0;

    const float g = (float)val(kWE_GradAdd, 0.0);
    if (g > 0.f) {
        const float rad = (float)val(kWE_GradAngle, 0.0) * 0.01745329251994f;
        e->grad_add = g;
        e->grad_dx = std::sin(rad);
        e->grad_dy = std::cos(rad);
        float pmin = 0.f, pmax = 0.f;
        bool first = true;
        const float xs[2] = {0.f, layer_w}, ys[2] = {0.f, layer_h};
        for (int i = 0; i < 2; ++i)
            for (int j = 0; j < 2; ++j) {
                const float p = xs[i] * e->grad_dx + ys[j] * e->grad_dy;
                if (first || p < pmin) pmin = p;
                if (first || p > pmax) pmax = p;
                first = false;
            }
        e->grad_min = pmin;
        e->grad_inv_range = 1.f / (pmax - pmin > 1e-3f ? pmax - pmin : 1e-3f);
    }

    const float width = (float)val(kWE_BorderWidth, 0.0) / 100.f;
    const float opacity = (float)val(kWE_BorderOpacity, 100.0) / 100.f;
    const bool border = width > 0.f && opacity > 0.f;
    e->border_half = width > 0.f ? 0.5f * width : 0.f;
    e->border_soft = border ? (float)val(kWE_BorderSoftness, 0.0) / 100.f : 0.f;
    e->border_shift = (float)val(kWE_BorderShift, 0.0) / 100.f;
    if (border) {
        e->border_opacity = opacity > 1.f ? 1.f : opacity;
        if (has(kWE_BorderColor)) {
            e->border_r = rec.col[idx[kWE_BorderColor]][0];
            e->border_g = rec.col[idx[kWE_BorderColor]][1];
            e->border_b = rec.col[idx[kWE_BorderColor]][2];
        }
    }

    const float amount = (float)val(kWE_GlowAmount, 0.0);
    const float gw = (float)val(kWE_GlowWidth, 0.0) / 100.f;
    float wmax = 0.f;
    if (amount > 0.f && gw > 0.f) {
        const float scale[3] = {(float)val(kWE_GlowWidthR, 1.0), (float)val(kWE_GlowWidthG, 1.0),
                                (float)val(kWE_GlowWidthB, 1.0)};
        const float col[3] = {has(kWE_GlowColor) ? rec.col[idx[kWE_GlowColor]][0] : 1.f,
                              has(kWE_GlowColor) ? rec.col[idx[kWE_GlowColor]][1] : 1.f,
                              has(kWE_GlowColor) ? rec.col[idx[kWE_GlowColor]][2] : 1.f};
        float* glow[3] = {&e->glow_r, &e->glow_g, &e->glow_b};
        float* inv[3] = {&e->glow_inv_wr, &e->glow_inv_wg, &e->glow_inv_wb};
        for (int c = 0; c < 3; ++c) {
            const float w = gw * (scale[c] > 0.f ? scale[c] : 0.f);
            if (w > 1e-6f && col[c] > 0.f) {
                *glow[c] = amount * col[c];
                *inv[c] = 1.f / w;
                if (w > wmax) wmax = w;
            }
        }
        if (wmax > 0.f) {
            e->noise_amp = (float)val(kWE_GlowNoise, 0.0);
            if (e->noise_amp < 0.f) e->noise_amp = 0.f;
            const float freq = (float)val(kWE_GlowNoiseFreq, 16.0);
            const float h = layer_h > 1.f ? layer_h : 1.f;
            e->noise_cell = h / (freq > 0.1f ? freq : 0.1f);
            e->noise_phase = (float)(rec.time_sec * val(kWE_GlowNoiseSpeed, 0.0));
        }
    }
    const bool glow = wmax > 0.f;
    e->active = (border || glow) ? 1 : 0;
    if (e->active) {
        // How far the band and the glow's visible part (3 widths: exp(-9)) reach from the edge's middle: the band and
        // glow fade in and out with progress over it (mrd::WipeEdgeEnvelope), never moving the reveal itself.
        float reach = 0.f;
        if (border) reach = 0.5f * e->border_soft;
        if (glow && 3.f * wmax > reach) reach = 3.f * wmax;
        e->reach = std::fabs(e->border_shift) + e->border_half + reach;
    }
}

// The time_varying hook's answer for the edge block: Auto Transition reads the frame, a boiling glow the time.
inline bool WipeEdgeTimeVarying(const Recipe& rec, const int (&idx)[kWipeEdgeSlots]) {
    auto v = [&](int slot) { return idx[slot] > 0 && idx[slot] < Recipe::kMaxParams ? rec.v[idx[slot]] : 0.0; };
    if (v(kWE_Auto) != 0.0) return true;
    return v(kWE_GlowAmount) > 0.0 && v(kWE_GlowWidth) > 0.0 && v(kWE_GlowNoise) > 0.0 && v(kWE_GlowNoiseSpeed) != 0.0;
}

// The edge block into a kernel's values (MRD_WIPE_EDGE_VALUES order).
inline void FillWipeEdgeValues(mrd::MrdWipeEdgeValues& v, const mrd::WipeEdge& e) {
    v.edgeActive = e.active;
    v.edgeSwap = e.swap;
    v.edgeReach = e.reach;
    v.gradAdd = e.grad_add;
    v.gradDx = e.grad_dx;
    v.gradDy = e.grad_dy;
    v.gradMin = e.grad_min;
    v.gradInvRange = e.grad_inv_range;
    v.borderHalf = e.border_half;
    v.borderSoft = e.border_soft;
    v.borderShift = e.border_shift;
    v.borderOpacity = e.border_opacity;
    v.borderR = e.border_r;
    v.borderG = e.border_g;
    v.borderB = e.border_b;
    v.glowR = e.glow_r;
    v.glowG = e.glow_g;
    v.glowB = e.glow_b;
    v.glowInvWR = e.glow_inv_wr;
    v.glowInvWG = e.glow_inv_wg;
    v.glowInvWB = e.glow_inv_wb;
    v.noiseAmp = e.noise_amp;
    v.noiseCell = e.noise_cell;
    v.noisePhase = e.noise_phase;
}

// Depth-dispatched CPU run for any shape whose args embed a WipeCommon `c`.
template <class ARGS>
PF_Err RunWipeCpu(const CpuCtx& ctx, ARGS args,
                  void (*f8)(const mrd::ConstView<mrd::Px8>&, const mrd::ConstView<mrd::Px8>&,
                             const mrd::View<mrd::Px8>&, const ARGS&),
                  void (*f16)(const mrd::ConstView<mrd::Px16>&, const mrd::ConstView<mrd::Px16>&,
                              const mrd::View<mrd::Px16>&, const ARGS&),
                  void (*ff)(const mrd::ConstView<mrd::PxF>&, const mrd::ConstView<mrd::PxF>&,
                             const mrd::View<mrd::PxF>&, const ARGS&)) {
    args.c.origin_ax = ctx.origin_x;
    args.c.origin_ay = ctx.origin_y;
    args.c.origin_bx = ctx.origin2_x;
    args.c.origin_by = ctx.origin2_y;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32: {
            mrd::ConstView<mrd::Px8> b{};
            if (ctx.src2) b = SrcView<mrd::Px8>(ctx.src2);
            f8(SrcView<mrd::Px8>(ctx.src), b, DstView<mrd::Px8>(ctx.dst), args);
            return PF_Err_NONE;
        }
        case PF_PixelFormat_ARGB64: {
            mrd::ConstView<mrd::Px16> b{};
            if (ctx.src2) b = SrcView<mrd::Px16>(ctx.src2);
            f16(SrcView<mrd::Px16>(ctx.src), b, DstView<mrd::Px16>(ctx.dst), args);
            return PF_Err_NONE;
        }
        case PF_PixelFormat_ARGB128: {
            mrd::ConstView<mrd::PxF> b{};
            if (ctx.src2) b = SrcView<mrd::PxF>(ctx.src2);
            ff(SrcView<mrd::PxF>(ctx.src), b, DstView<mrd::PxF>(ctx.dst), args);
            return PF_Err_NONE;
        }
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

// Fill the standard GPU values prefix; returns the world to bind as B
// (A doubles as a placeholder when the layer param is disconnected).
inline const PF_EffectWorld* FillWipePrefix(mrd::MrdWipeValuesPrefix& v, const GpuCtx& ctx,
                                            const mrd::WipeCommon& c) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    const PF_EffectWorld* b = ctx.src2 ? ctx.src2 : ctx.src;
    v.aPitch = (int)(ctx.src->rowbytes / kBpp);
    v.bPitch = (int)(b->rowbytes / kBpp);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
    v.in16f = 0;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.aW = ctx.src->width;
    v.aH = ctx.src->height;
    v.bW = b->width;
    v.bH = b->height;
    v.offAX = ctx.origin_x;
    v.offAY = ctx.origin_y;
    v.offBX = ctx.origin2_x;
    v.offBY = ctx.origin2_y;
    v.hasB = ctx.src2 ? 1 : 0;
    v.layerX0 = c.layer_x0;
    v.layerY0 = c.layer_y0;
    v.progress = c.progress;
    v.softness = c.softness;
    v.invert = c.invert ? 1 : 0;
    FillWipeEdgeValues(v.e, c.e);
    return b;
}

inline PF_Err RunWipeGpu(const GpuCtx& ctx, const char* kernel, const PF_EffectWorld* b,
                         const void* values, size_t size) {
    GpuDispatch d[1];
    d[0] = {kernel, (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
            {ctx.src, b, ctx.dst, nullptr}, 3, values, size};
    return GpuRun(ctx, d, 1);
}

}  // namespace aegl
