// Effect-side helpers for procedural textures (mrd/texture.h): the shared
// UI block (size / detail / evolution / shift / seed / colorize / composite)
// decodes here, each effect adds its kind parameters; one kernel body
// (core/kernels/mrd_texture_device.h) serves every texture.
#pragma once

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/texture.h"
#include "mrd_kernel_values.h"

namespace aegl {

// Shared block: param indices supplied by each effect's generated enum.
// detail / evolution (+ evolution_speed) / seed may be -1 for kinds that do not
// use octaves, evolve, or hash (octaves then 4, evolution 0, salt 0).
struct TextureParamIdx {
    int size, detail, evolution, evolution_speed, shift_x, shift_y, seed;
    int color_mode, color1, color2, cycles, phase, phase_speed, blend, opacity, fill;
};

inline void FillTextureCommon(mrd::TextureArgs& a, const Recipe& rec, const TextureParamIdx& i) {
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    a.inv_dsx = rec.dsx > 0.f ? 1.f / rec.dsx : 1.f;
    a.inv_dsy = rec.dsy > 0.f ? 1.f / rec.dsy : 1.f;
    const double t = rec.time_sec;
    a.cell = (float)(rec.v[i.size] < 2.0 ? 2.0 : rec.v[i.size]);
    int oct = i.detail >= 0 ? (int)(rec.v[i.detail] + 0.5) : 4;
    a.octaves = oct < 1 ? 1 : (oct > 8 ? 8 : oct);
    a.evo = i.evolution >= 0 ? (float)(rec.v[i.evolution] + rec.v[i.evolution_speed] * t) : 0.f;
    a.shx = (float)(rec.v[i.shift_x] * t);
    a.shy = (float)(rec.v[i.shift_y] * t);
    a.salt = i.seed >= 0 ? (uint32_t)((int32_t)rec.v[i.seed] * 9973) : 0u;
    a.color_mode = (int)rec.v[i.color_mode];
    for (int c = 0; c < 3; ++c) {
        a.c0[c] = rec.col[i.color1][c];
        a.c1[c] = rec.col[i.color2][c];
    }
    a.psy_cycles = (float)rec.v[i.cycles];
    a.psy_phase = (float)((rec.v[i.phase] + rec.v[i.phase_speed] * t) / 360.0);
    a.blend = (int)rec.v[i.blend];
    a.opacity = (float)(rec.v[i.opacity] / 100.0);
    a.fill = rec.v[i.fill] != 0.0 ? 1 : 0;
}

inline bool TextureCommonTimeVarying(const Recipe& rec, const TextureParamIdx& i) {
    return (i.evolution_speed >= 0 && rec.v[i.evolution_speed] != 0.0) ||
           rec.v[i.shift_x] != 0.0 || rec.v[i.shift_y] != 0.0 || rec.v[i.phase_speed] != 0.0;
}

// Overlay-style generators (grid lines, shapes): one flat color composited by
// the kind's coverage (TextureEval .a); no noise / palette block. Fill is on,
// so a Normal-blend shape is opaque over transparent areas.
inline void FillTextureOverlay(mrd::TextureArgs& a, const Recipe& rec, int color, int blend,
                               int opacity) {
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    a.inv_dsx = rec.dsx > 0.f ? 1.f / rec.dsx : 1.f;
    a.inv_dsy = rec.dsy > 0.f ? 1.f / rec.dsy : 1.f;
    a.color_mode = 3;  // two-color ramp with both ends = the color
    for (int c = 0; c < 3; ++c) {
        a.c0[c] = rec.col[color][c];
        a.c1[c] = rec.col[color][c];
    }
    a.blend = (int)rec.v[blend];
    a.opacity = (float)(rec.v[opacity] / 100.0);
    a.fill = 1;
}

inline PF_Err RunTextureCpu(const CpuCtx& ctx, mrd::TextureArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::TextureRender(SrcView<mrd::Px8>(ctx.src), DstView<mrd::Px8>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::TextureRender(SrcView<mrd::Px16>(ctx.src), DstView<mrd::Px16>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::TextureRender(SrcView<mrd::PxF>(ctx.src), DstView<mrd::PxF>(ctx.dst), a);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline PF_Err RunTextureGpu(const GpuCtx& ctx, const mrd::TextureArgs& a) {
    constexpr int kBpp = 16;
    mrd::MrdTextureValues v;
    v.srcPitch = (int)(ctx.src->rowbytes / kBpp);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
    v.in16f = 0;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.offX = ctx.origin_x;
    v.offY = ctx.origin_y;
    v.layerX0 = a.layer_x0;
    v.layerY0 = a.layer_y0;
    v.invDsx = a.inv_dsx;
    v.invDsy = a.inv_dsy;
    v.kind = a.kind;
    v.cell = a.cell;
    v.octaves = a.octaves;
    v.shx = a.shx;
    v.shy = a.shy;
    v.evo = a.evo;
    v.salt = (int)a.salt;
    for (int k = 0; k < 12; ++k) v.k[k] = a.k[k];
    v.colorMode = a.color_mode;
    v.c0r = a.c0[0];
    v.c0g = a.c0[1];
    v.c0b = a.c0[2];
    v.c1r = a.c1[0];
    v.c1g = a.c1[1];
    v.c1b = a.c1[2];
    v.psyCycles = a.psy_cycles;
    v.psyPhase = a.psy_phase;
    v.blend = a.blend;
    v.opacity = a.opacity;
    v.fill = a.fill;
    GpuDispatch d[1];
    d[0] = {"MrdTexture", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
            {ctx.src, ctx.dst, nullptr, nullptr}, 2, &v, sizeof(v)};
    return GpuRun(ctx, d, 1);
}

}  // namespace aegl
