// aegl: CPU smart-render — pixel format discovery + effect hook invocation.
#include "aegl_internal.h"

#include "AEFX_SuiteHelper.h"

namespace aegl {

PF_Err RenderCpuDepths(const EffectDesc& desc, PF_InData* in_data, PF_OutData* out_data,
                       const RenderWorlds& w, const Recipe& rec) {
    PF_Err err = PF_Err_NONE, err2 = PF_Err_NONE;

    PF_WorldSuite2* world_suite = nullptr;
    ERR(AEFX_AcquireSuite(in_data, out_data, kPFWorldSuite, kPFWorldSuiteVersion2,
                          "Meridian: world suite unavailable", (void**)&world_suite));

    PF_PixelFormat format = PF_PixelFormat_INVALID;
    if (!err) ERR(world_suite->PF_GetPixelFormat(w.src, &format));

    if (!err) {
        CpuCtx ctx;
        ctx.in_data = in_data;
        ctx.src = w.src;
        ctx.dst = w.dst;
        ctx.format = format;
        ctx.origin_x = w.origin_x;
        ctx.origin_y = w.origin_y;
        ctx.src2 = w.src2;
        ctx.origin2_x = w.origin2_x;
        ctx.origin2_y = w.origin2_y;
        ctx.frames = w.frames;
        for (int k = 0; k < kMaxAuxLayers; ++k) {
            ctx.aux[k] = w.aux[k];
            ctx.aux_origin_x[k] = w.aux_origin_x[k];
            ctx.aux_origin_y[k] = w.aux_origin_y[k];
        }
        err = desc.hooks.render_cpu(ctx, rec);
    }

    if (world_suite) {
        ERR2(AEFX_ReleaseSuite(in_data, out_data, kPFWorldSuite, kPFWorldSuiteVersion2,
                               "Meridian: world suite release failed"));
    }
    return err ? err : err2;
}

}  // namespace aegl
