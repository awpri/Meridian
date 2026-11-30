// Effect-side helpers for the averaged-cell mosaic (mrd/cellavg.h): CPU run and
// the GPU pair MrdCellAvgCells (one thread per cell -> a cells world covering
// the cells that touch dst) then MrdCellAvg (lookup). Pad: one cell (+2).
#pragma once

#include <cmath>

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/cellavg.h"
#include "mrd_kernel_values.h"

namespace aegl {

inline PF_Err RunCellAvgCpu(const CpuCtx& ctx, mrd::CellAvgArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::CellAvgRender(SrcView<mrd::Px8>(ctx.src), DstView<mrd::Px8>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::CellAvgRender(SrcView<mrd::Px16>(ctx.src), DstView<mrd::Px16>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::CellAvgRender(SrcView<mrd::PxF>(ctx.src), DstView<mrd::PxF>(ctx.dst), a);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline PF_Err RunCellAvgGpu(const GpuCtx& ctx, const mrd::CellAvgArgs& a) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    const float cell = a.cell > 1.f ? a.cell : 1.f;
    const int lx0 = (int)a.layer_x0, ly0 = (int)a.layer_y0;
    const int kx0 = mrd::CellAvgIndex(lx0, a.inv_dsx, cell), kx1 = mrd::CellAvgIndex(lx0 + ctx.dst->width - 1, a.inv_dsx, cell);
    const int ky0 = mrd::CellAvgIndex(ly0, a.inv_dsy, cell), ky1 = mrd::CellAvgIndex(ly0 + ctx.dst->height - 1, a.inv_dsy, cell);
    const int cw = kx1 - kx0 + 1, ch = ky1 - ky0 + 1;
    PF_EffectWorld* cells = nullptr;
    PF_Err err = GpuCreateWorld(ctx, cw, ch, &cells);
    if (!err) {
        mrd::MrdCellAvgValues v;
        v.srcPitch = (int)(ctx.src->rowbytes / kBpp);
        v.cPitch = (int)(cells->rowbytes / kBpp);
        v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
        v.in16f = 0;
        v.srcW = ctx.src->width;
        v.srcH = ctx.src->height;
        v.dstW = ctx.dst->width;
        v.dstH = ctx.dst->height;
        v.cw = cw;
        v.ch = ch;
        v.kx0 = kx0;
        v.ky0 = ky0;
        v.lx0 = lx0;
        v.ly0 = ly0;
        v.sx0 = lx0 - ctx.origin_x;
        v.sy0 = ly0 - ctx.origin_y;
        v.cell = cell;
        v.invDsx = a.inv_dsx;
        v.invDsy = a.inv_dsy;
        GpuDispatch d[2];
        d[0] = {"MrdCellAvgCells", (unsigned)cw, (unsigned)ch, {ctx.src, cells, nullptr, nullptr}, 2, &v, sizeof(v)};
        d[1] = {"MrdCellAvg", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height, {cells, ctx.dst, nullptr, nullptr},
                2, &v, sizeof(v)};
        err = GpuRun(ctx, d, 2);
    }
    const PF_Err e2 = cells ? GpuDisposeWorld(ctx, cells) : PF_Err_NONE;
    return err ? err : e2;
}

}  // namespace aegl
