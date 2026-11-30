// The AEGL Metal shim's per-(effect, device) kernel table (aegl/src/gpu_metal.mm): its size and its loud
// failure. Drives the REAL aegl::GpuDeviceSetup (the code every shipped plug-in runs at GPU_DEVICE_SETUP) with a
// synthetic effect whose Metal source declares N trivial kernels, through a minimal fake of the host's
// GPU device suite — no After Effects. The table held 16 kernels and the setup loop stopped at the limit
// without an error, so an effect listing more got its first 16 and a "kernel not found" only at its first
// dispatch; it now holds aegl::kMaxGpuKernels (32: MRD Z Glow lists the glow engine's 7 and the depth engine's 19) and an effect that lists more fails its setup (After
// Effects then falls back to the CPU path) instead of failing a dispatch.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "aegl_internal.h"

#include "AE_EffectGPUSuites.h"
#include "SPBasic.h"

namespace {

id<MTLDevice> g_device = nil;

SPAPI PF_Err GDeviceCount(PF_ProgPtr, A_u_long* n) {
    *n = 1;
    return PF_Err_NONE;
}
SPAPI PF_Err GDeviceInfo(PF_ProgPtr, A_u_long idx, PF_GPUDeviceInfo* info) {
    if (idx != 0) return PF_Err_BAD_CALLBACK_PARAM;
    std::memset(info, 0, sizeof(*info));
    info->device_framework = PF_GPU_Framework_METAL;
    info->compatibleB = true;
    info->devicePV = (void*)g_device;
    return PF_Err_NONE;
}
SPAPI PF_Err GUnused(PF_ProgPtr, A_u_long) { return PF_Err_NONE; }
SPAPI PF_Err GAlloc(PF_ProgPtr, A_u_long, size_t, void**) { return PF_Err_UNRECOGNIZED_PARAM_TYPE; }
SPAPI PF_Err GFree(PF_ProgPtr, A_u_long, void*) { return PF_Err_UNRECOGNIZED_PARAM_TYPE; }
SPAPI PF_Err GPurge(PF_ProgPtr, A_u_long, size_t, size_t*) { return PF_Err_UNRECOGNIZED_PARAM_TYPE; }
SPAPI PF_Err GCreate(PF_ProgPtr, A_u_long, A_long, A_long, PF_RationalScale, PF_Field, PF_PixelFormat, PF_Boolean,
                     PF_EffectWorld**) {
    return PF_Err_UNRECOGNIZED_PARAM_TYPE;
}
SPAPI PF_Err GDispose(PF_ProgPtr, PF_EffectWorld*) { return PF_Err_UNRECOGNIZED_PARAM_TYPE; }
SPAPI PF_Err GData(PF_ProgPtr, PF_EffectWorld*, void**) { return PF_Err_UNRECOGNIZED_PARAM_TYPE; }
SPAPI PF_Err GSize(PF_ProgPtr, PF_EffectWorld*, size_t*) { return PF_Err_UNRECOGNIZED_PARAM_TYPE; }
SPAPI PF_Err GDevice(PF_ProgPtr, PF_EffectWorld*, A_u_long* idx) {
    *idx = 0;
    return PF_Err_NONE;
}

PF_GPUDeviceSuite1 g_suite = {GDeviceCount, GDeviceInfo, GUnused, GUnused, GAlloc, GFree, GPurge, GAlloc,
                              GFree,        GPurge,      GCreate, GDispose, GData, GSize,  GDevice};

int g_acquired = 0;
SPAPI SPErr SAcquire(const char* name, int32 version, const void** suite) {
    *suite = nullptr;
    if (!std::strcmp(name, kPFGPUDeviceSuite) && version == kPFGPUDeviceSuiteVersion1) {
        *suite = &g_suite;
        ++g_acquired;
    }
    return *suite ? kSPNoError : kSPBadParameterError;
}
SPAPI SPErr SRelease(const char*, int32) {
    --g_acquired;
    return kSPNoError;
}

PF_Err NoRender(const aegl::GpuCtx&, const aegl::Recipe&) { return PF_Err_NONE; }
PF_Err NoCpu(const aegl::CpuCtx&, const aegl::Recipe&) { return PF_Err_NONE; }

int g_checks = 0, g_fails = 0;
void Check(bool ok, const char* what, int n) {
    ++g_checks;
    if (!ok) {
        ++g_fails;
        std::printf("  FAIL [%d kernels] %s\n", n, what);
    }
}

// One GPU_DEVICE_SETUP of an effect declaring `declared` kernels K0 .. K(declared - 1), of which `defined` exist in
// its source (the rest are listed but missing). Returns the setup's error code.
PF_Err Setup(int declared, int defined, bool* got_data, bool* got_flag) {
    std::string src;
    for (int k = 0; k < defined; ++k)
        src += "kernel void K" + std::to_string(k) + "(device float* a [[buffer(0)]], uint i [[thread_position_in_grid]]) { a[i] = " +
               std::to_string(k) + ".0f; }\n";
    std::vector<std::string> names((size_t)declared);
    std::vector<const char*> name_ptrs((size_t)declared);
    for (int k = 0; k < declared; ++k) {
        names[(size_t)k] = "K" + std::to_string(k);
        name_ptrs[(size_t)k] = names[(size_t)k].c_str();
    }
    aegl::EffectDesc desc;
    std::memset(&desc, 0, sizeof(desc));
    desc.display_name = "Synthetic";
    desc.hooks.render_cpu = NoCpu;
    desc.hooks.metal_source = src.c_str();
    desc.hooks.metal_kernel_names = name_ptrs.data();
    desc.hooks.metal_kernel_count = declared;
    desc.hooks.render_gpu = NoRender;

    SPBasicSuite basic;
    std::memset(&basic, 0, sizeof(basic));
    basic.AcquireSuite = SAcquire;
    basic.ReleaseSuite = SRelease;
    PF_InData in_data;
    std::memset(&in_data, 0, sizeof(in_data));
    in_data.pica_basicP = &basic;
    PF_OutData out_data;
    std::memset(&out_data, 0, sizeof(out_data));
    PF_GPUDeviceSetupInput in{PF_GPU_Framework_METAL, 0};
    PF_GPUDeviceSetupOutput out{nullptr};
    PF_GPUDeviceSetupExtra extra{&in, &out};
    const PF_Err err = aegl::GpuDeviceSetup(desc, &in_data, &out_data, &extra);
    *got_data = out.gpu_data != nullptr;
    *got_flag = (out_data.out_flags2 & PF_OutFlag2_SUPPORTS_GPU_RENDER_F32) != 0;
    if (out.gpu_data) {
        PF_GPUDeviceSetdownInput sd{out.gpu_data, PF_GPU_Framework_METAL, 0};
        PF_GPUDeviceSetdownExtra sx{&sd};
        Check(aegl::GpuDeviceSetdown(desc, &in_data, &out_data, &sx) == PF_Err_NONE, "setdown", declared);
    }
    Check(g_acquired == 0, "the device suite is released on every path", declared);
    return err;
}

}  // namespace

int main() {
    @autoreleasepool {
        g_device = MTLCreateSystemDefaultDevice();
        if (!g_device) {
            std::printf("SKIP: no Metal device available\n");
            return 0;
        }
        std::printf("smoke aegl GPU kernel table: limit %d, on %s\n", aegl::kMaxGpuKernels, [[g_device name] UTF8String]);
        bool data, flag;

        // Within the limit: the table is built, one pipeline state per kernel (a missing one would fail the setup).
        for (const int n : {1, 3, 16, 17, 19, 22, 24, 26, aegl::kMaxGpuKernels}) {
            const PF_Err e = Setup(n, n, &data, &flag);
            Check(e == PF_Err_NONE, "setup succeeds within the table size", n);
            Check(data && flag, "gpu_data and SUPPORTS_GPU_RENDER_F32 are set", n);
        }
        // Past the limit: the setup fails (the host falls back to the CPU path) and hands back no table.
        for (const int n : {aegl::kMaxGpuKernels + 1, 33, 40}) {
            const PF_Err e = Setup(n, n, &data, &flag);
            Check(e != PF_Err_NONE, "an effect listing more kernels than the table holds fails its setup", n);
            Check(!data && !flag, "no gpu_data and no GPU flag after the failure", n);
        }
        // A listed kernel the source does not define fails too (never a half-built table).
        {
            const PF_Err e = Setup(22, 21, &data, &flag);
            Check(e != PF_Err_NONE && !data && !flag, "a missing kernel fails the setup", 22);
        }
        // A framework the effect does not support is a quiet no-op (CPU fallback): no error, no table.
        {
            aegl::EffectDesc desc;
            std::memset(&desc, 0, sizeof(desc));
            desc.hooks.render_cpu = NoCpu;  // no Metal source at all
            PF_InData in_data;
            std::memset(&in_data, 0, sizeof(in_data));
            PF_OutData out_data;
            std::memset(&out_data, 0, sizeof(out_data));
            PF_GPUDeviceSetupInput in{PF_GPU_Framework_METAL, 0};
            PF_GPUDeviceSetupOutput out{nullptr};
            PF_GPUDeviceSetupExtra extra{&in, &out};
            Check(aegl::GpuDeviceSetup(desc, &in_data, &out_data, &extra) == PF_Err_NONE && !out.gpu_data,
                  "an effect without Metal kernels is a quiet no-op", 0);
        }
        std::printf("%s - %d checks, %d failures\n", g_fails ? "FAILED" : "PASSED", g_checks, g_fails);
        return g_fails ? 1 : 0;
    }
}
