// T2-31 MRD Light 3D — decode + pad + CPU render (light3d engine: a point op).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/mrd_views.h"
#include "effect_gen.h"

namespace fx_light_3d {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    (void)rec;
    *pad_x = 0;
    *pad_y = 0;
}

bool Clip(const aegl::Recipe&) { return true; }  // lighting never grows the layer

template <class P>
void Render(const aegl::CpuCtx& ctx, mrd::Light3DArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    a.origin2_x = ctx.origin2_x;
    a.origin2_y = ctx.origin2_y;
    mrd::Light3DRender(aegl::SrcView<P>(ctx.src), ctx.src2 ? aegl::SrcView<P>(ctx.src2) : mrd::ConstView<P>{},
                       aegl::DstView<P>(ctx.dst), a);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::Light3DArgs a = Decode(rec);
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            Render<mrd::Px8>(ctx, a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            Render<mrd::Px16>(ctx, a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            Render<mrd::PxF>(ctx, a);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

}  // namespace

mrd::Light3DArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_light_3d_gen;
    mrd::Light3DArgs a;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    a.nlights = std::min(std::max((int)std::lround(rec.v[kParam_Lights]), 1), mrd::kLight3DMaxLights);
    const int kp[4] = {kParam_Light1Position, kParam_Light2Position, kParam_Light3Position, kParam_Light4Position};
    const int kh[4] = {kParam_Light1Height, kParam_Light2Height, kParam_Light3Height, kParam_Light4Height};
    const int kc[4] = {kParam_Light1Color, kParam_Light2Color, kParam_Light3Color, kParam_Light4Color};
    const int ki[4] = {kParam_Light1Intensity, kParam_Light2Intensity, kParam_Light3Intensity,
                       kParam_Light4Intensity};
    for (int k = 0; k < mrd::kLight3DMaxLights; ++k) {
        a.lp[k][0] = (float)rec.v[kp[k]];
        a.lp[k][1] = (float)rec.v2[kp[k]];
        a.lp[k][2] = std::max((float)rec.v[kh[k]], 1.f) * ds;
        const float in = (float)(rec.v[ki[k]] / 100.0);
        for (int c = 0; c < 3; ++c) a.lc[k][c] = rec.col[kc[k]][c] * in;
    }
    const float amb = (float)(rec.v[kParam_Ambient] / 100.0);
    for (int c = 0; c < 3; ++c) a.amb[c] = rec.col[kParam_AmbientColor][c] * amb;
    a.kd = (float)(rec.v[kParam_Diffuse] / 100.0);
    a.ks = (float)(rec.v[kParam_Specular] / 100.0);
    a.shin = std::max((float)rec.v[kParam_Shininess], 1.f);
    a.falloff = std::max((float)rec.v[kParam_FalloffDistance], 0.f) * ds;
    a.y_up = (int)rec.v[kParam_NormalMapY] == 2 ? 0 : 1;
    a.show_normals = rec.v[kParam_ShowNormals] != 0.0 ? 1 : 0;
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
        Clip,     // lighting never grows the layer
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_light_3d
