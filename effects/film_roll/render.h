// T8-75 MRD Film Roll — effect hooks surface (a vertical roll + the film damage op 10).
#pragma once
#include "aegl/aegl.h"
#include "mrd/gather.h"

namespace fx_film_roll {

const aegl::EffectHooks& Hooks();

// The roll: this layer at layer row t = y + offset, the frame line below its
// last row, then the incoming layer (render px).
struct Roll {
    float offset = 0.f, h = 1.f, line = 0.f;
    float lc[3] = {0.f, 0.f, 0.f};
    int margin = 0;       // the composed plane's margin around dst (render px): the damage's reach
    bool on = false;      // false at exactly 0% / 100%: straight copies
    float mix = 0.f;      // which layer the straight copy shows (0 A, 1 B)
};
Roll DecodeRoll(const aegl::Recipe& rec);
mrd::GatherArgs DecodeDamage(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_film_roll
