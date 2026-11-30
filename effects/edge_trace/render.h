// T0-11 MRD Edge Trace — effect hooks surface (consumed by generated registration.cpp).
#pragma once
#include "aegl/aegl.h"
#include "mrd/edgetrace.h"

namespace fx_edge_trace {

const aegl::EffectHooks& Hooks();

mrd::EdgeTraceArgs Decode(const aegl::Recipe& rec, int ox, int oy);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_edge_trace
