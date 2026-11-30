// T7-02 MRD Retime — frames hook + decode + CPU render (time engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/flow_effect.h"
#include "aegl/time_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_retime {
namespace {

// The input frames this TimeOp reads, as offsets (frames) from the current one.
int Frames(const aegl::Recipe& rec, int* off, int max) {
    using namespace fx_retime_gen;
    int n = 0;
    (void)max;
    const double src = rec.v[kParam_AnchorFrame] + ((double)rec.frame - rec.v[kParam_AnchorFrame]) * rec.v[kParam_Speed] / 100.0;
    if (rec.v[kParam_FrameBlend] == 0.0) {
        const long s = std::lround(src);
        if (s != rec.frame) off[n++] = (int)(s - rec.frame);
        return n;
    }
    const double f0 = std::floor(src);
    off[n++] = (int)((long)f0 - rec.frame);
    if (src - f0 > 1e-6) off[n++] = (int)((long)f0 + 1 - rec.frame);
    return n;
}

bool Motion(const aegl::Recipe& rec) {
    using namespace fx_retime_gen;
    return rec.v[kParam_FrameBlend] != 0.0 && rec.v[kParam_MotionCompensated] != 0.0;
}

// Motion needs every frame whole (the match never depends on the ROI); plain blends read pixel for pixel.
void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    *pad_x = 0;
    *pad_y = 0;
    if (Motion(rec)) aegl::WarpGlobalPad(rec, pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunFlowTimeCpu(ctx, Decode(rec), DecodeFlow(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_retime_gen;
    (void)rec;
    return true;
}

}  // namespace

const aegl::TimeHooks& Time() {
    static const aegl::TimeHooks t = {Frames};
    return t;
}

mrd::TimeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_retime_gen;
    mrd::TimeArgs a;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    a.lh = std::max(lh, 1.f);
    (void)lw;
    a.n = rec.n_frames;
    a.op = mrd::kToSum;
    a.cur_w = 0.f;
    a.norm = 1.f;
    const double src = rec.v[kParam_AnchorFrame] + ((double)rec.frame - rec.v[kParam_AnchorFrame]) * rec.v[kParam_Speed] / 100.0;
    const float fr = (float)(src - std::floor(src));
    if (a.n == 2) {
        for (int c = 0; c < 4; ++c) {
            a.f[0].w[c] = 1.f - fr;
            a.f[1].w[c] = fr;
        }
    }
    if (a.n == 0) a.mix = 0.f;
    if (a.n == 1 && rec.frame_offset[0] == 0) a.mix = 0.f;
    if (a.n == 2 && Motion(rec)) {
        // The in-between moment at fraction fr: frame 0's content has moved fr of the way along v, frame 1's
        // (1 - fr) still has to — so each is sampled that far back / ahead of the pixel (bilinear taps).
        a.lens_on = 2;
        for (int k = 0; k < 2; ++k) {
            a.f[k].affine = 1;
            a.f[k].lens = k == 0 ? -fr : 1.f - fr;
        }
    }
    return a;
}

mrd::FlowArgs DecodeFlow(const aegl::Recipe& rec) {
    using namespace fx_retime_gen;
    mrd::FlowArgs f;
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    f.lw = std::max(lw, 1.f);
    f.lh = std::max(lh, 1.f);
    const double ds = 0.5 * (rec.dsx + rec.dsy);
    f.block = std::max(8, ((int)std::lround(rec.v[kParam_BlockSize] * ds) + 2) / 4 * 4);
    // Coarse px are 4 render px: the search covers +-(4 cr + 3) render px.
    f.cr = std::min(std::max((int)std::ceil((rec.v[kParam_SearchRange] * ds - 3.0) / 4.0), 1), mrd::kFlowMaxCoarse);
    return f;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        Pad, RenderCpu,
#if MRD_HAS_METAL
        MetalSource(), kMetalKernelNames, kMetalKernelCount, RenderGpu,
#else
        nullptr, nullptr, 0, nullptr,
#endif
        nullptr,  // other frames may show pixels where this one has none
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_retime
