// T0-07 MRD Mosaic Average — GPU dispatch (MrdCellAvgCells, then MrdCellAvg).
#include "render.h"

#include "aegl/cellavg_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_mosaic_average {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdCellAvgCells", "MrdCellAvg"};
const int kMetalKernelCount = 2;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunCellAvgGpu(ctx, Decode(rec));
}

}  // namespace fx_mosaic_average
