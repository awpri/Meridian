// T8-76 MRD Film Dissolve — effect hooks surface (a gamma-domain crossfade).
#pragma once
#include "aegl/aegl.h"
#include "mrd/image.h"

namespace fx_film_dissolve {

const aegl::EffectHooks& Hooks();

// The film dissolve of straight pixels A and B at mix t (0..1) in gamma g:
// premultiplied linear light (c^g x a) mixed, re-encoded (^(1/g)); t <= 0 and
// t >= 1 return the inputs exactly. Device mirror: MrdFilmDissolve.
mrd::F4 FilmDissolvePixel(const mrd::F4& A, const mrd::F4& B, float t, float g);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_film_dissolve
