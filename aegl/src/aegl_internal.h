// aegl-internal declarations shared across dispatch/params/render/gpu TUs.
#pragma once
#include "aegl/aegl.h"

namespace aegl {

struct RecipeBox {
    Recipe recipe;
};

// params.cpp
PF_Err SetupParams(const EffectDesc&, PF_InData*, PF_OutData*);
PF_Err BuildRecipe(const EffectDesc&, PF_InData*, Recipe&);
// PF_Cmd_UPDATE_PARAMS_UI / PF_Cmd_USER_CHANGED_PARAM: grey out / re-enable the manifest's `enabled_when` targets.
void UpdateParamsUi(const EffectDesc&, PF_InData*, PF_ParamDef* params[]);

PF_Err FillRecipeFromParams(const EffectDesc&, PF_InData*, PF_ParamDef* params[], Recipe&);

// analysis.cpp (effects with EffectDesc::analysis): the AnalysisData param, the render-side read, the UI selectors.
PF_Err AnalysisAddParam(const EffectDesc&, PF_InData*, const ParamSpec&, int uid);
PF_Err AnalysisArbitrary(const EffectDesc&, PF_InData*, PF_OutData*, PF_ArbParamsExtra*);
PF_Err AnalysisPrepare(const EffectDesc&, PF_InData*, Recipe&);
PF_Err AnalysisUserChanged(const EffectDesc&, PF_InData*, PF_OutData*, PF_ParamDef* params[], void* extra);
PF_Err AnalysisUpdateUi(const EffectDesc&, PF_InData*, PF_OutData*, PF_ParamDef* params[]);

// Shared bundle of per-frame world pointers/origins (src2 null when absent).
struct RenderWorlds {
    PF_EffectWorld* src;
    PF_EffectWorld* dst;
    int origin_x, origin_y;
    PF_EffectWorld* src2;
    int origin2_x, origin2_y;
    const FrameSet* frames = nullptr;  // TimeOp effects
    PF_EffectWorld* aux[kMaxAuxLayers] = {};
    int aux_origin_x[kMaxAuxLayers] = {}, aux_origin_y[kMaxAuxLayers] = {};
};

// render_cpu.cpp
PF_Err RenderCpuDepths(const EffectDesc&, PF_InData*, PF_OutData*, const RenderWorlds&,
                       const Recipe&);

// gpu_metal.mm (stubs on non-Apple until other backends land)
PF_Err GpuDeviceSetup(const EffectDesc&, PF_InData*, PF_OutData*, PF_GPUDeviceSetupExtra*);
PF_Err GpuDeviceSetdown(const EffectDesc&, PF_InData*, PF_OutData*, PF_GPUDeviceSetdownExtra*);
PF_Err RenderGpuFramework(const EffectDesc&, PF_InData*, PF_OutData*, PF_SmartRenderExtra*,
                          const RenderWorlds&, const Recipe&);

// arb_stops.cpp: the host-handle layer of the gradient-stops arbitrary param
// (the codecs / model are mrd_core's, mrd/gradstops.h).
bool ReadStopsHandle(PF_InData*, PF_Handle, mrd::GradStops*);
bool WriteStopsHandle(PF_InData*, PF_Handle, const mrd::GradStops&);

// stops_ui.cpp (DrawBot, Mac / Windows) or stops_ui_stub.cpp (the Linux rig,
// which has no UI): PF_Cmd_EVENT for the gradient-stops control.
PF_Err StopsUiEvent(const EffectDesc&, PF_InData*, PF_OutData*, PF_ParamDef* params[], PF_EventExtra*);

// First Layer-type param's AE index (1-based), or 0 when the effect has none.
inline int LayerParamIndex(const EffectDesc& desc) {
    for (int i = 1; i < desc.num_params; ++i) {
        if (desc.params[i - 1].type == ParamType::Layer) return i;
    }
    return 0;
}

// The (k + 1)-th layer param after the first (aux layer k), or 0.
inline int AuxLayerParamIndex(const EffectDesc& desc, int k) {
    int seen = -1;
    for (int i = 1; i < desc.num_params; ++i) {
        if (desc.params[i - 1].type != ParamType::Layer) continue;
        if (seen == k) return i;
        ++seen;
    }
    return 0;
}

// True when the hooks can render on the given framework (drives both the
// pre-render GPU_RENDER_POSSIBLE flag and device setup).
inline bool SupportsFramework(const EffectHooks& h, PF_GPU_Framework g) {
#if defined(MRD_GPU_OPENCL_RIG)
    // Linux verification rig only (tests/host/gpu_opencl.cpp): the same kernel
    // set, run through the kernel system's OpenCL expansion. Never shipped.
    return g == PF_GPU_Framework_OPENCL && h.metal_source != nullptr && h.render_gpu != nullptr;
#elif defined(AE_OS_MAC)
    return g == PF_GPU_Framework_METAL && h.metal_source != nullptr && h.render_gpu != nullptr;
#else
    (void)h; (void)g;
    return false;  // CUDA/DirectX arrive with INF-08
#endif
}

}  // namespace aegl
