// Wipe edge parameter sets shared by the wipe GPU smokes (smoke_wipe_circle / _line / _generic): the CPU reference
// (mrd::WipeEdge) and the kernel values (mrd::MrdWipeEdgeValues, the order of MRD_WIPE_EDGE_VALUES; a copy of
// aegl::FillWipeEdgeValues, which needs the AE SDK headers the smokes do not carry).
#pragma once

#include "mrd/transition.h"
#include "mrd_kernel_values.h"

namespace wipe_edge_test {

constexpr int kSets = 3;  // 0 = none (the wipe as before), 1 = soft band + direction swapped, 2 = band + glow + noise + gradient

// Soft rims only: a hard band's in/out test (t <= half) may land on either side for a pixel whose distance differs by
// an ulp between libm and Metal, which is a whole-colour flip, not a parity signal. mrdtest covers the hard band on the CPU.
inline mrd::WipeEdge Set(int which, float frame_w, float frame_h) {
    mrd::WipeEdge e;
    if (which == 0) return e;
    e.active = 1;
    e.border_half = 0.04f;
    e.border_soft = 0.03f;
    e.border_opacity = 0.85f;
    e.border_r = 0.9f;
    e.border_g = 0.2f;
    e.border_b = 0.1f;
    e.border_shift = which == 1 ? 0.02f : -0.01f;
    e.swap = which == 1 ? 1 : 0;
    if (which == 2) {
        e.glow_r = 1.6f;
        e.glow_g = 1.2f;
        e.glow_b = 0.8f;
        e.glow_inv_wr = 1.f / 0.08f;
        e.glow_inv_wg = 1.f / 0.096f;
        e.glow_inv_wb = 1.f / 0.112f;
        e.noise_amp = 0.7f;
        e.noise_cell = frame_h / 6.f;
        e.noise_phase = 3.4f;
        // Left to right, with values that put no pixel's timed field exactly on a hard matte's switch point (a tie the
        // CPU and the GPU's FMA may break differently: a whole-colour flip, not a parity signal).
        e.grad_add = 1.37f;
        e.grad_dx = 1.f;
        e.grad_dy = 0.f;
        e.grad_min = -0.71f;
        e.grad_inv_range = 1.f / (frame_w * 1.13f);
    }
    const float reach = which == 2 ? 3.f * 0.112f : 0.5f * e.border_soft;
    e.reach = (e.border_shift < 0.f ? -e.border_shift : e.border_shift) + e.border_half + reach;
    return e;
}

inline mrd::MrdWipeEdgeValues Values(const mrd::WipeEdge& e) {
    mrd::MrdWipeEdgeValues v;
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
    return v;
}

// The edge sets' budget: the band's soft rim (0.03 of the field wide, a slope of ~33) and the glow's exp() turn a
// 1-ulp field difference between libm and Metal (~3e-7 here) into ~1e-5: measured 2026-11-06, the worst of sets 1 / 2
// over the 18 shapes with a 1e-5 plain budget is 1.17e-5 (cellular, set 1). 5e-5 leaves 4x; the trig shapes keep their
// own 5e-4 (measured worst 2.8e-5, moire).
inline float Eps(int which, float plain) { return which == 0 ? plain : (plain > 5e-5f ? plain : 5e-5f); }

}  // namespace wipe_edge_test
