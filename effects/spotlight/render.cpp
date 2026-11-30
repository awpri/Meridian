// T2-21 MRD Spotlight — decode + pad + CPU render (gather engine, op 16).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_spotlight {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    *pad_x = 0;
    *pad_y = 0;
}


PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_spotlight_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 16;
    float lw = (float)rec.ref_width * rec.dsx, lh = (float)rec.ref_height * rec.dsy;  // render px
    if (lw < 1.f || lh < 1.f) {
        lw = (float)(rec.in_rect.right - rec.in_rect.left);
        lh = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
    (void)lw;
    (void)lh;
    {
        // Light 1: position (render px, height above the plane), unit axis to
        // the aim point, inner/outer cone cosines, reference distance d0.
        const double px = rec.v[kParam_Light1Position], py = rec.v2[kParam_Light1Position];
        const double pz = std::max(rec.v[kParam_Light1Height], 1.0) * 0.5 * (rec.dsx + rec.dsy);
        const double axv = rec.v[kParam_Light1Aim] - px, ayv = rec.v2[kParam_Light1Aim] - py, azv = -pz;
        const double d0 = std::sqrt(axv * axv + ayv * ayv + azv * azv);
        const double half = rec.v[kParam_Light1Beam] * 0.5 * 0.017453292519943295;
        const double soft = std::fabs(rec.v[kParam_Light1Softness]) * 0.5 * 0.017453292519943295;
        a.p[0] = (float)px;
        a.p[1] = (float)py;
        a.p[2] = (float)pz;
        a.p[3] = (float)(axv / d0);
        a.p[4] = (float)(ayv / d0);
        a.p[5] = (float)(azv / d0);
        a.p[6] = (float)std::cos(std::min(std::max(half - soft, 0.0), 3.14));
        a.p[7] = (float)std::cos(std::min(std::max(half + soft, 1e-4), 3.14));
        a.p[8] = (float)(rec.v[kParam_Light1Intensity] / 100.0);
        a.p[9] = rec.col[kParam_Light1Color][0];
        a.p[10] = rec.col[kParam_Light1Color][1];
        a.p[11] = rec.col[kParam_Light1Color][2];
        a.p[12] = (float)d0;
    }
    {
        // Light 2: position (render px, height above the plane), unit axis to
        // the aim point, inner/outer cone cosines, reference distance d0.
        const double px = rec.v[kParam_Light2Position], py = rec.v2[kParam_Light2Position];
        const double pz = std::max(rec.v[kParam_Light2Height], 1.0) * 0.5 * (rec.dsx + rec.dsy);
        const double axv = rec.v[kParam_Light2Aim] - px, ayv = rec.v2[kParam_Light2Aim] - py, azv = -pz;
        const double d0 = std::sqrt(axv * axv + ayv * ayv + azv * azv);
        const double half = rec.v[kParam_Light2Beam] * 0.5 * 0.017453292519943295;
        const double soft = std::fabs(rec.v[kParam_Light2Softness]) * 0.5 * 0.017453292519943295;
        a.p[13] = (float)px;
        a.p[14] = (float)py;
        a.p[15] = (float)pz;
        a.p[16] = (float)(axv / d0);
        a.p[17] = (float)(ayv / d0);
        a.p[18] = (float)(azv / d0);
        a.p[19] = (float)std::cos(std::min(std::max(half - soft, 0.0), 3.14));
        a.p[20] = (float)std::cos(std::min(std::max(half + soft, 1e-4), 3.14));
        a.p[21] = (float)(rec.v[kParam_Light2Intensity] / 100.0);
        a.p[22] = rec.col[kParam_Light2Color][0];
        a.p[23] = rec.col[kParam_Light2Color][1];
        a.p[24] = rec.col[kParam_Light2Color][2];
        a.p[25] = (float)d0;
    }
    a.i[0] = rec.v[kParam_Light2Enable] != 0.0 ? 2 : 1;
    a.p[26] = (float)(rec.v[kParam_Ambient] / 100.0) * rec.col[kParam_AmbientColor][0];
    a.p[27] = (float)(rec.v[kParam_Ambient] / 100.0) * rec.col[kParam_AmbientColor][1];
    a.p[28] = (float)(rec.v[kParam_Ambient] / 100.0) * rec.col[kParam_AmbientColor][2];
    a.p[29] = (float)rec.v[kParam_Falloff];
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
        nullptr,  // light spreads past the layer
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_spotlight
