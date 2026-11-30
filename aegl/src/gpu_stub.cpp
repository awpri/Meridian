// aegl: GPU stubs for platforms whose backends aren't wired up yet.
// Windows CUDA/DirectX arrive with INF-08; until then effects run their
// (mandatory) CPU path there. Never compiled on macOS.
#include "aegl_internal.h"

namespace aegl {

PF_Err GpuDeviceSetup(const EffectDesc&, PF_InData*, PF_OutData*, PF_GPUDeviceSetupExtra*) {
    return PF_Err_NONE;  // no GPU flags set -> host uses the CPU path
}

PF_Err GpuDeviceSetdown(const EffectDesc&, PF_InData*, PF_OutData*, PF_GPUDeviceSetdownExtra*) {
    return PF_Err_NONE;
}

PF_Err GpuCreateWorld(const GpuCtx&, int, int, PF_EffectWorld**) {
    return PF_Err_UNRECOGNIZED_PARAM_TYPE;
}

PF_Err GpuDisposeWorld(const GpuCtx&, PF_EffectWorld*) {
    return PF_Err_UNRECOGNIZED_PARAM_TYPE;
}

PF_Err GpuRun(const GpuCtx&, const GpuDispatch*, int) {
    return PF_Err_UNRECOGNIZED_PARAM_TYPE;
}

PF_Err GpuReadWorld(const GpuCtx&, const PF_EffectWorld*, float*) {
    return PF_Err_UNRECOGNIZED_PARAM_TYPE;
}

PF_Err GpuWriteWorld(const GpuCtx&, PF_EffectWorld*, const float*) {
    return PF_Err_UNRECOGNIZED_PARAM_TYPE;
}

PF_Err RenderGpuFramework(const EffectDesc&, PF_InData*, PF_OutData*, PF_SmartRenderExtra*,
                          const RenderWorlds&, const Recipe&) {
    return PF_Err_UNRECOGNIZED_PARAM_TYPE;  // unreachable: PreRender never offers GPU here
}

}  // namespace aegl
