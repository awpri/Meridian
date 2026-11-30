// T8-52 MRD Tile Scatter — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/transition_x.h"

namespace fx_tile_scatter {

const aegl::EffectHooks& Hooks();
mrd::TileScatterArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_tile_scatter
