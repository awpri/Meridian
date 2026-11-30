// Bridge between AE effect worlds and mrd_core image views.
// The static_asserts pin AE's CPU pixel layouts (ARGB order) to mrd's structs;
// if an SDK update ever changes them, effects fail to compile instead of
// silently corrupting channels. (GPU worlds are BGRA float4 — a different
// order — handled in kernels, never through these views.)
#pragma once

#include <cstddef>

#include "aegl/aegl.h"
#include "mrd/image.h"

namespace aegl {

static_assert(sizeof(mrd::Px8) == sizeof(PF_Pixel8), "PF_Pixel8 layout drift");
static_assert(offsetof(mrd::Px8, alpha) == offsetof(PF_Pixel8, alpha), "PF_Pixel8.alpha moved");
static_assert(offsetof(mrd::Px8, red) == offsetof(PF_Pixel8, red), "PF_Pixel8.red moved");
static_assert(offsetof(mrd::Px8, blue) == offsetof(PF_Pixel8, blue), "PF_Pixel8.blue moved");

static_assert(sizeof(mrd::Px16) == sizeof(PF_Pixel16), "PF_Pixel16 layout drift");
static_assert(offsetof(mrd::Px16, alpha) == offsetof(PF_Pixel16, alpha), "PF_Pixel16.alpha moved");
static_assert(offsetof(mrd::Px16, red) == offsetof(PF_Pixel16, red), "PF_Pixel16.red moved");

static_assert(sizeof(mrd::PxF) == sizeof(PF_PixelFloat), "PF_PixelFloat layout drift");
static_assert(offsetof(mrd::PxF, alpha) == offsetof(PF_PixelFloat, alpha), "PF_PixelFloat.alpha moved");
static_assert(offsetof(mrd::PxF, red) == offsetof(PF_PixelFloat, red), "PF_PixelFloat.red moved");

template <class P>
mrd::ConstView<P> SrcView(const PF_EffectWorld* w) {
    return {reinterpret_cast<const P*>(w->data), w->width, w->height, w->rowbytes};
}

template <class P>
mrd::View<P> DstView(PF_EffectWorld* w) {
    return {reinterpret_cast<P*>(w->data), w->width, w->height, w->rowbytes};
}

}  // namespace aegl
