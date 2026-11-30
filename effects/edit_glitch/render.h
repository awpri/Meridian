// T7-13 MRD Edit Glitch — effect hooks surface (time engine; TimeOp).
#pragma once
#include <cstdint>

#include "aegl/aegl.h"
#include "mrd/timeops.h"

namespace fx_edit_glitch {

const aegl::EffectHooks& Hooks();
const aegl::TimeHooks& Time();
mrd::TimeArgs Decode(const aegl::Recipe& rec);

// Shuffle Whole Clip: the clip frame output frame f shows — piece f / len of
// the clip's ceil(total / len) pieces shows piece ShuffleIndex(f / len) at the
// same phase (looping inside a short last piece). Frames outside [0, total)
// show themselves.
long ShuffledFrame(long f, long total, long len, uint32_t seed);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_edit_glitch
