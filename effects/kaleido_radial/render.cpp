// T3-34 MRD Kaleido Radial — pad + CPU render (warp engine).
#include "render.h"

#include <cmath>

#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_kaleido_radial {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_kaleido_radial_gen;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWarpCpu(ctx, Decode(rec), mrd::KaleidoRender<mrd::Px8>, mrd::KaleidoRender<mrd::Px16>,
                            mrd::KaleidoRender<mrd::PxF>);
}

}  // namespace

mrd::KaleidoArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_kaleido_radial_gen;
    mrd::KaleidoArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    a.mode = 5;
    a.cx = (float)rec.v[kParam_Center];
    a.cy = (float)rec.v2[kParam_Center];
    const double sz = rec.v[kParam_Size] < 2.0 ? 2.0 : rec.v[kParam_Size];
    a.size = (float)(sz * 0.5 * (rec.dsx + rec.dsy));
    const double mr = rec.v[kParam_MirrorRotation] * 0.017453292519943295;
    a.mcos = (float)std::cos(mr);
    a.msin = (float)std::sin(mr);
    a.slices = (float)std::floor(rec.v[kParam_Slices] + 0.5);
    a.slices = a.slices < 1.f ? 1.f : a.slices;
    a.in_x = (float)rec.v[kParam_SourceCenter];
    a.in_y = (float)rec.v2[kParam_SourceCenter];
    // Inside transform: the source turns by +rotation and grows by zoom.
    const double z = rec.v[kParam_InsideZoom] / 100.0;
    const double iz = 1.0 / (z < 0.01 ? 0.01 : z);
    const double ir = rec.v[kParam_InsideRotation] * 0.017453292519943295;
    a.m00 = (float)(std::cos(ir) * iz);
    a.m01 = (float)(std::sin(ir) * iz);
    a.m10 = (float)(-std::sin(ir) * iz);
    a.m11 = (float)(std::cos(ir) * iz);
    float fw, fh;
    aegl::WarpLayerDims(rec, &fw, &fh);
    a.fw = fw;
    a.fh = fh;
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
        aegl::WarpClip,  // warps never grow the layer
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_kaleido_radial
