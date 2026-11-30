// T7-14 MRD Reverse — effect hooks surface (time engine; TimeOp).
#pragma once
#include "aegl/aegl.h"
#include "mrd/timeops.h"

namespace fx_reverse {

const aegl::EffectHooks& Hooks();
const aegl::TimeHooks& Time();
mrd::TimeArgs Decode(const aegl::Recipe& rec);

// Each Edit: the clip frame output frame f shows — pieces of len frames each
// play backwards in place (a short last piece of a total-frame clip within
// itself; total 0 = unknown). Frames outside [0, total) show themselves.
long EditReversedFrame(long f, long total, long len);
// Whole Clip: total - 1 - f inside [0, total); f itself otherwise.
long ClipReversedFrame(long f, long total);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_reverse
