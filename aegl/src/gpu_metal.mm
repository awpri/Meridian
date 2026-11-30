// aegl: Metal GPU host shim (macOS). Follows SDK_Invert_ProcAmp's pattern:
// kernels are compiled at GPU_DEVICE_SETUP from an embedded, build-time
// preprocessed source string; worlds arrive as MTLBuffers via PF_GPUDeviceSuite1.
// Compiled WITHOUT ARC (manual retain/release, like the sample).
#include "aegl_internal.h"

#include "AEFX_SuiteHelper.h"

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cstdlib>
#include <cstring>

namespace aegl {
namespace {

// The pipeline table size. An effect with more kernels than this fails its device setup loudly (the loop
// below used to stop at the limit and leave the rest "missing" until a dispatch failed): MRD Z Defocus runs
// the relief engine's three kernels and the depth engine's nineteen (22).
constexpr int kMaxKernels = kMaxGpuKernels;

// Per-(effect, device) pipeline table; lives in extra->output->gpu_data.
struct MetalFxData {
    void* pipelines[kMaxKernels];  // id<MTLComputePipelineState>, retained
    const char* names[kMaxKernels];
    int count;
};

// Plugins must not rely on a host autorelease pool (SDK guidance).
struct ScopedPool {
    NSAutoreleasePool* pool;
    ScopedPool() : pool([[NSAutoreleasePool alloc] init]) {}
    ~ScopedPool() { [pool release]; }
};

inline NSUInteger DivUp(NSUInteger a, NSUInteger b) { return (a + b - 1) / b; }

// The kernel source was preprocessed at build time with stub <metal_*> headers,
// so the real Metal stdlib must be re-introduced at runtime compile.
constexpr const char* kMetalPrelude = "#include <metal_stdlib>\nusing namespace metal;\n";

}  // namespace

PF_Err GpuDeviceSetup(const EffectDesc& desc, PF_InData* in_data, PF_OutData* out_data,
                      PF_GPUDeviceSetupExtra* extra) {
    // Unsupported frameworks: succeed without setting GPU flags -> CPU fallback.
    if (extra->input->what_gpu != PF_GPU_Framework_METAL ||
        !SupportsFramework(desc.hooks, PF_GPU_Framework_METAL)) {
        return PF_Err_NONE;
    }

    ScopedPool pool;
    PF_Err err = PF_Err_NONE, err2 = PF_Err_NONE;

    PF_GPUDeviceSuite1* gpu_suite = nullptr;
    ERR(AEFX_AcquireSuite(in_data, out_data, kPFGPUDeviceSuite, kPFGPUDeviceSuiteVersion1,
                          "Meridian: GPU device suite unavailable", (void**)&gpu_suite));

    PF_GPUDeviceInfo device_info;
    AEFX_CLR_STRUCT(device_info);
    if (!err) {
        ERR(gpu_suite->GetDeviceInfo(in_data->effect_ref, extra->input->device_index, &device_info));
    }

    if (!err) {
        id<MTLDevice> device = (id<MTLDevice>)device_info.devicePV;
        NSString* source = [NSString stringWithFormat:@"%s%s", kMetalPrelude, desc.hooks.metal_source];
        NSError* ns_err = nil;
        id<MTLLibrary> library = [[device newLibraryWithSource:source options:nil error:&ns_err] autorelease];
        // Compile warnings also set ns_err; a nil library is the real failure signal.
        if (!library) {
            err = PF_Err_INTERNAL_STRUCT_DAMAGED;
        }

        MetalFxData* data = nullptr;
        if (!err && desc.hooks.metal_kernel_count > kMaxKernels) err = PF_Err_INTERNAL_STRUCT_DAMAGED;
        if (!err) {
            data = (MetalFxData*)std::calloc(1, sizeof(MetalFxData));
            if (!data) err = PF_Err_OUT_OF_MEMORY;
        }

        for (int i = 0; !err && i < desc.hooks.metal_kernel_count && i < kMaxKernels; ++i) {
            NSString* name = [NSString stringWithUTF8String:desc.hooks.metal_kernel_names[i]];
            id<MTLFunction> fn = [[library newFunctionWithName:name] autorelease];
            if (!fn) {
                err = PF_Err_INTERNAL_STRUCT_DAMAGED;
                break;
            }
            NSError* pso_err = nil;
            id<MTLComputePipelineState> pso = [device newComputePipelineStateWithFunction:fn error:&pso_err];
            if (!pso) {
                err = PF_Err_INTERNAL_STRUCT_DAMAGED;
                break;
            }
            data->pipelines[i] = (void*)pso;  // retained by new*
            data->names[i] = desc.hooks.metal_kernel_names[i];
            data->count = i + 1;
        }

        if (!err) {
            extra->output->gpu_data = data;
            out_data->out_flags2 = PF_OutFlag2_SUPPORTS_GPU_RENDER_F32;  // sample's DEVICE_SETUP pattern
        } else if (data) {
            for (int i = 0; i < data->count; ++i) {
                [(id<MTLComputePipelineState>)data->pipelines[i] release];
            }
            std::free(data);
        }
    }

    if (gpu_suite) {
        ERR2(AEFX_ReleaseSuite(in_data, out_data, kPFGPUDeviceSuite, kPFGPUDeviceSuiteVersion1,
                               "Meridian: GPU device suite release failed"));
    }
    return err ? err : err2;
}

PF_Err GpuDeviceSetdown(const EffectDesc& desc, PF_InData* in_data, PF_OutData* out_data,
                        PF_GPUDeviceSetdownExtra* extra) {
    (void)desc; (void)in_data; (void)out_data;
    if (extra->input->what_gpu == PF_GPU_Framework_METAL && extra->input->gpu_data) {
        ScopedPool pool;
        MetalFxData* data = (MetalFxData*)extra->input->gpu_data;
        for (int i = 0; i < data->count; ++i) {
            [(id<MTLComputePipelineState>)data->pipelines[i] release];
        }
        std::free(data);
    }
    return PF_Err_NONE;
}

PF_Err GpuCreateWorld(const GpuCtx& ctx, int w, int h, PF_EffectWorld** out) {
    return ctx.gpu_suite->CreateGPUWorld(ctx.effect_ref, ctx.device_index, w, h,
                                         ctx.src->pix_aspect_ratio, ctx.in_data->field,
                                         PF_PixelFormat_GPU_BGRA128, false, out);
}

PF_Err GpuDisposeWorld(const GpuCtx& ctx, PF_EffectWorld* world) {
    return ctx.gpu_suite->DisposeGPUWorld(ctx.effect_ref, world);
}

PF_Err GpuRun(const GpuCtx& ctx, const GpuDispatch* dispatches, int count) {
    ScopedPool pool;
    PF_Err err = PF_Err_NONE;

    MetalFxData* data = (MetalFxData*)ctx.fx_gpu_data;
    if (!data) return PF_Err_INTERNAL_STRUCT_DAMAGED;

    id<MTLCommandQueue> queue = (id<MTLCommandQueue>)ctx.queue_pv;
    id<MTLCommandBuffer> cmd = [queue commandBuffer];
    id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];

    for (int i = 0; i < count && !err; ++i) {
        const GpuDispatch& d = dispatches[i];

        id<MTLComputePipelineState> pso = nil;
        for (int k = 0; k < data->count; ++k) {
            if (0 == std::strcmp(data->names[k], d.kernel)) {
                pso = (id<MTLComputePipelineState>)data->pipelines[k];
                break;
            }
        }
        if (!pso) {
            err = PF_Err_INTERNAL_STRUCT_DAMAGED;
            break;
        }

        [enc setComputePipelineState:pso];
        for (int w = 0; w < d.n_worlds && !err; ++w) {
            void* mem = nullptr;
            err = ctx.gpu_suite->GetGPUWorldData(ctx.effect_ref,
                                                 const_cast<PF_EffectWorld*>(d.worlds[w]), &mem);
            if (!err) [enc setBuffer:(id<MTLBuffer>)mem offset:0 atIndex:(NSUInteger)w];
        }
        if (err) break;

        [enc setBytes:d.values length:d.values_size atIndex:(NSUInteger)d.n_worlds];

        // Successive dispatches in one encoder are hazard-tracked by Metal, so a
        // pass reading the previous pass's output world is ordered correctly
        // (the sample relies on the same behavior).
        MTLSize tpg = MTLSizeMake([pso threadExecutionWidth], 16, 1);
        MTLSize groups = MTLSizeMake(DivUp(d.grid_w, tpg.width), DivUp(d.grid_h, tpg.height), 1);
        [enc dispatchThreadgroups:groups threadsPerThreadgroup:tpg];
    }

    [enc endEncoding];
    if (!err) {
        [cmd commit];
        if ([cmd error]) err = PF_Err_INTERNAL_STRUCT_DAMAGED;
    }
    return err;
}

// Host <-> device copies go through a shared-storage staging buffer and a blit on the effect's own queue: the world's
// buffer may be private (a discrete GPU) and need not be CPU-visible, and the queue's order makes the copy follow every
// dispatch committed before it (GpuRun commits without waiting). The wait is only for the copy itself.
PF_Err GpuReadWorld(const GpuCtx& ctx, const PF_EffectWorld* world, float* out) {
    if (!world || !out || !ctx.queue_pv || !ctx.device_pv) return PF_Err_BAD_CALLBACK_PARAM;
    ScopedPool pool;
    void* mem = nullptr;
    PF_Err err = ctx.gpu_suite->GetGPUWorldData(ctx.effect_ref, const_cast<PF_EffectWorld*>(world), &mem);
    if (err) return err;
    if (!mem) return PF_Err_INTERNAL_STRUCT_DAMAGED;
    id<MTLBuffer> src = (id<MTLBuffer>)mem;
    const size_t rb = (size_t)world->rowbytes, h = (size_t)world->height, row = (size_t)world->width * 16;
    const size_t bytes = rb * h;
    if (bytes == 0 || row > rb || bytes > [src length]) return PF_Err_BAD_CALLBACK_PARAM;
    id<MTLBuffer> stage = [(id<MTLDevice>)ctx.device_pv newBufferWithLength:bytes options:MTLResourceStorageModeShared];
    if (!stage) return PF_Err_OUT_OF_MEMORY;
    id<MTLCommandBuffer> cmd = [(id<MTLCommandQueue>)ctx.queue_pv commandBuffer];
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    [blit copyFromBuffer:src sourceOffset:0 toBuffer:stage destinationOffset:0 size:bytes];
    [blit endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    if ([cmd error]) {
        err = PF_Err_INTERNAL_STRUCT_DAMAGED;
    } else {
        const char* p = (const char*)[stage contents];
        for (size_t y = 0; y < h; ++y) std::memcpy(out + y * (size_t)world->width * 4, p + y * rb, row);
    }
    [stage release];
    return err;
}

PF_Err GpuWriteWorld(const GpuCtx& ctx, PF_EffectWorld* world, const float* in) {
    if (!world || !in || !ctx.queue_pv || !ctx.device_pv) return PF_Err_BAD_CALLBACK_PARAM;
    ScopedPool pool;
    void* mem = nullptr;
    PF_Err err = ctx.gpu_suite->GetGPUWorldData(ctx.effect_ref, world, &mem);
    if (err) return err;
    if (!mem) return PF_Err_INTERNAL_STRUCT_DAMAGED;
    id<MTLBuffer> dst = (id<MTLBuffer>)mem;
    const size_t rb = (size_t)world->rowbytes, h = (size_t)world->height, row = (size_t)world->width * 16;
    const size_t bytes = rb * h;
    if (bytes == 0 || row > rb || bytes > [dst length]) return PF_Err_BAD_CALLBACK_PARAM;
    id<MTLBuffer> stage = [(id<MTLDevice>)ctx.device_pv newBufferWithLength:bytes options:MTLResourceStorageModeShared];
    if (!stage) return PF_Err_OUT_OF_MEMORY;
    char* p = (char*)[stage contents];
    std::memset(p, 0, bytes);
    for (size_t y = 0; y < h; ++y) std::memcpy(p + y * rb, in + y * (size_t)world->width * 4, row);
    id<MTLCommandBuffer> cmd = [(id<MTLCommandQueue>)ctx.queue_pv commandBuffer];
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    [blit copyFromBuffer:stage sourceOffset:0 toBuffer:dst destinationOffset:0 size:bytes];
    [blit endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    if ([cmd error]) err = PF_Err_INTERNAL_STRUCT_DAMAGED;
    [stage release];
    return err;
}

PF_Err RenderGpuFramework(const EffectDesc& desc, PF_InData* in_data, PF_OutData* out_data,
                          PF_SmartRenderExtra* extra, const RenderWorlds& w, const Recipe& rec) {
    if (extra->input->what_gpu != PF_GPU_Framework_METAL) {
        return PF_Err_UNRECOGNIZED_PARAM_TYPE;  // other backends: INF-08
    }

    PF_Err err = PF_Err_NONE, err2 = PF_Err_NONE;
    PF_GPUDeviceSuite1* gpu_suite = nullptr;
    PF_WorldSuite2* world_suite = nullptr;

    ERR(AEFX_AcquireSuite(in_data, out_data, kPFGPUDeviceSuite, kPFGPUDeviceSuiteVersion1,
                          "Meridian: GPU device suite unavailable", (void**)&gpu_suite));
    ERR(AEFX_AcquireSuite(in_data, out_data, kPFWorldSuite, kPFWorldSuiteVersion2,
                          "Meridian: world suite unavailable", (void**)&world_suite));

    PF_PixelFormat format = PF_PixelFormat_INVALID;
    if (!err) ERR(world_suite->PF_GetPixelFormat(w.src, &format));
    if (!err && format != PF_PixelFormat_GPU_BGRA128) err = PF_Err_UNRECOGNIZED_PARAM_TYPE;

    PF_GPUDeviceInfo device_info;
    AEFX_CLR_STRUCT(device_info);
    if (!err) {
        ERR(gpu_suite->GetDeviceInfo(in_data->effect_ref, extra->input->device_index, &device_info));
    }

    if (!err) {
        GpuCtx ctx;
        ctx.in_data = in_data;
        ctx.effect_ref = in_data->effect_ref;
        ctx.src = w.src;
        ctx.dst = w.dst;
        ctx.origin_x = w.origin_x;
        ctx.origin_y = w.origin_y;
        ctx.what_gpu = extra->input->what_gpu;
        ctx.device_index = extra->input->device_index;
        ctx.device_pv = device_info.devicePV;
        ctx.queue_pv = device_info.command_queuePV;
        ctx.fx_gpu_data = const_cast<void*>(extra->input->gpu_data);
        ctx.gpu_suite = gpu_suite;
        ctx.src2 = w.src2;
        ctx.origin2_x = w.origin2_x;
        ctx.origin2_y = w.origin2_y;
        ctx.frames = w.frames;
        for (int k = 0; k < kMaxAuxLayers; ++k) {
            ctx.aux[k] = w.aux[k];
            ctx.aux_origin_x[k] = w.aux_origin_x[k];
            ctx.aux_origin_y[k] = w.aux_origin_y[k];
        }
        err = desc.hooks.render_gpu(ctx, rec);
    }

    if (world_suite) {
        ERR2(AEFX_ReleaseSuite(in_data, out_data, kPFWorldSuite, kPFWorldSuiteVersion2,
                               "Meridian: world suite release failed"));
    }
    if (gpu_suite) {
        ERR2(AEFX_ReleaseSuite(in_data, out_data, kPFGPUDeviceSuite, kPFGPUDeviceSuiteVersion1,
                               "Meridian: GPU device suite release failed"));
    }
    return err ? err : err2;
}

}  // namespace aegl
