// T6-22 MRD Deflicker Color — decode + pad + CPU render (time engine, deflicker path).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/time_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_deflicker_color {
namespace {

// The input frames the reference averages, as offsets from the current one.
int Frames(const aegl::Recipe& rec, int* off, int max) {
    using namespace fx_deflicker_color_gen;
    int n = 0;
    const int w = std::min(std::max((int)std::lround(rec.v[kParam_Window]), 1), max / 2);
    for (int k = 1; k <= w; ++k) {
        off[n++] = -k;
        off[n++] = k;
    }
    return n;
}

// Global: the cell means read the whole layer frame (ROI-independent).
void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::WarpGlobalPad(rec, pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTimeGainCpu(ctx, Decode(rec));
}

}  // namespace

const aegl::TimeHooks& Time() {
    static const aegl::TimeHooks t = {Frames};
    return t;
}

mrd::TimeGainArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_deflicker_color_gen;
    mrd::TimeGainArgs a;
    aegl::WarpLayerDims(rec, &a.lw, &a.lh);
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    // Grid: cells Cell Size percent of the frame width, square-ish.
    const double cs = std::min(std::max(rec.v[kParam_CellSize] / 100.0, 0.01), 1.0);
    a.gx = std::min(std::max((int)std::lround(1.0 / cs), 1), mrd::kTimeGainMaxCells);
    a.gy = std::min(std::max((int)std::lround((double)a.lh / std::max((double)a.lw * cs, 1.0)), 1), mrd::kTimeGainMaxCells);
    const float mc = std::max((float)(rec.v[kParam_MaxCorrection] / 100.0), 0.f);
    a.gmax = 1.f + mc;
    a.gmin = 1.f / (1.f + mc);
    a.strength = (float)(rec.v[kParam_Strength] / 100.0);
    a.n = rec.n_frames;
    a.cur_w = 1.f;
    a.norm = 1.f / (1.f + (float)a.n);
    a.per_channel = 1;
    a.matte_mode = (int)rec.v[kParam_MatteChannel] == 2 ? 2 : 1;  // zeroed without a Matte
    a.matte_aux = 0;  // the first layer param
    return a;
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
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_deflicker_color
