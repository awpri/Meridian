// aegl GPU backend on OpenCL — the Linux verification rig's stand-in for
// aegl/src/gpu_metal.mm (tests/host only; never shipped). Same structure as
// the Metal shim: kernels built at GPU_DEVICE_SETUP from an embedded source
// string, worlds reached through PF_GPUDeviceSuite1, dispatches run in order
// on one queue. The source is the kernel system's OpenCL expansion of the
// effect's single-source .kernel (kernels_opencl.h), supplied by the test
// executable through mrdrig::OpenCLSource().
//
// Beyond Metal's checks this backend verifies the value ABI: every dispatch's
// values struct is split into 4-byte words, one per kernel argument, and the
// kernel's declared argument count must equal worlds + words exactly.
#include "aegl_internal.h"

#include "AEFX_SuiteHelper.h"
#include "rig_opencl.h"

#define CL_TARGET_OPENCL_VERSION 120
#include <CL/cl.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace aegl {
namespace {

constexpr int kMaxKernels = 32;  // = aegl::kMaxGpuKernels (aegl/include/aegl/aegl.h)

struct ClFxData {
    cl_program program;
    cl_kernel kernels[kMaxKernels];
    const char* names[kMaxKernels];
    int count;
};

// Unsuffixed literals are float (Metal has no double; this keeps OpenCL's
// arithmetic in the same precision class as the Metal build).
constexpr const char* kBuildOptions = "-cl-std=CL1.2 -cl-single-precision-constant";

}  // namespace

PF_Err GpuDeviceSetup(const EffectDesc& desc, PF_InData* in_data, PF_OutData* out_data,
                      PF_GPUDeviceSetupExtra* extra) {
    if (extra->input->what_gpu != PF_GPU_Framework_OPENCL ||
        !SupportsFramework(desc.hooks, PF_GPU_Framework_OPENCL)) {
        return PF_Err_NONE;
    }
    const char* source = mrdrig::OpenCLSource();
    if (!source) return PF_Err_NONE;  // no kernels embedded -> CPU only

    PF_Err err = PF_Err_NONE, err2 = PF_Err_NONE;
    PF_GPUDeviceSuite1* gpu_suite = nullptr;
    ERR(AEFX_AcquireSuite(in_data, out_data, kPFGPUDeviceSuite, kPFGPUDeviceSuiteVersion1,
                          "Meridian: GPU device suite unavailable", (void**)&gpu_suite));
    PF_GPUDeviceInfo info;
    AEFX_CLR_STRUCT(info);
    if (!err) ERR(gpu_suite->GetDeviceInfo(in_data->effect_ref, extra->input->device_index, &info));

    ClFxData* data = nullptr;
    if (!err) {
        cl_context ctx = (cl_context)info.contextPV;
        cl_device_id dev = (cl_device_id)info.devicePV;
        cl_int e = 0;
        cl_program prog = clCreateProgramWithSource(ctx, 1, &source, nullptr, &e);
        if (e == CL_SUCCESS) e = clBuildProgram(prog, 1, &dev, kBuildOptions, nullptr, nullptr);
        if (e != CL_SUCCESS) {
            size_t n = 0;
            clGetProgramBuildInfo(prog, dev, CL_PROGRAM_BUILD_LOG, 0, nullptr, &n);
            std::string log(n, '\0');
            clGetProgramBuildInfo(prog, dev, CL_PROGRAM_BUILD_LOG, n, &log[0], nullptr);
            std::fprintf(stderr, "gpu_opencl: kernel build failed (%d):\n%s\n", e, log.c_str());
            if (prog) clReleaseProgram(prog);
            err = PF_Err_INTERNAL_STRUCT_DAMAGED;
        } else {
            data = (ClFxData*)std::calloc(1, sizeof(ClFxData));
            data->program = prog;
            for (int i = 0; i < desc.hooks.metal_kernel_count && i < kMaxKernels; ++i) {
                cl_kernel k = clCreateKernel(prog, desc.hooks.metal_kernel_names[i], &e);
                if (e != CL_SUCCESS) {
                    std::fprintf(stderr, "gpu_opencl: kernel %s missing (%d)\n",
                                 desc.hooks.metal_kernel_names[i], e);
                    err = PF_Err_INTERNAL_STRUCT_DAMAGED;
                    break;
                }
                data->kernels[i] = k;
                data->names[i] = desc.hooks.metal_kernel_names[i];
                data->count = i + 1;
            }
        }
    }

    if (!err) {
        extra->output->gpu_data = data;
        out_data->out_flags2 = PF_OutFlag2_SUPPORTS_GPU_RENDER_F32;  // Metal shim's pattern
    } else if (data) {
        for (int i = 0; i < data->count; ++i) clReleaseKernel(data->kernels[i]);
        clReleaseProgram(data->program);
        std::free(data);
    }
    if (gpu_suite) {
        ERR2(AEFX_ReleaseSuite(in_data, out_data, kPFGPUDeviceSuite, kPFGPUDeviceSuiteVersion1,
                               "Meridian: GPU device suite release failed"));
    }
    return err ? err : err2;
}

PF_Err GpuDeviceSetdown(const EffectDesc&, PF_InData*, PF_OutData*,
                        PF_GPUDeviceSetdownExtra* extra) {
    if (extra->input->what_gpu == PF_GPU_Framework_OPENCL && extra->input->gpu_data) {
        ClFxData* data = (ClFxData*)extra->input->gpu_data;
        for (int i = 0; i < data->count; ++i) clReleaseKernel(data->kernels[i]);
        clReleaseProgram(data->program);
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
    ClFxData* data = (ClFxData*)ctx.fx_gpu_data;
    if (!data) return PF_Err_INTERNAL_STRUCT_DAMAGED;
    cl_command_queue queue = (cl_command_queue)ctx.queue_pv;

    for (int i = 0; i < count; ++i) {
        const GpuDispatch& d = dispatches[i];
        cl_kernel k = nullptr;
        for (int j = 0; j < data->count; ++j) {
            if (!std::strcmp(data->names[j], d.kernel)) k = data->kernels[j];
        }
        if (!k) {
            std::fprintf(stderr, "gpu_opencl: dispatch of unknown kernel %s\n", d.kernel);
            return PF_Err_INTERNAL_STRUCT_DAMAGED;
        }
        if (d.values_size % 4 != 0) {
            std::fprintf(stderr, "gpu_opencl: %s values struct is %zu bytes (not 4-byte words)\n",
                         d.kernel, d.values_size);
            return PF_Err_INTERNAL_STRUCT_DAMAGED;
        }
        const cl_uint words = (cl_uint)(d.values_size / 4);
        cl_uint nargs = 0;
        clGetKernelInfo(k, CL_KERNEL_NUM_ARGS, sizeof(nargs), &nargs, nullptr);
        if (nargs != (cl_uint)d.n_worlds + words) {
            std::fprintf(stderr,
                         "gpu_opencl: %s ABI mismatch: kernel declares %u args, dispatch "
                         "passes %d worlds + %u value words\n",
                         d.kernel, nargs, d.n_worlds, words);
            return PF_Err_INTERNAL_STRUCT_DAMAGED;
        }
        cl_uint arg = 0;
        for (int w = 0; w < d.n_worlds; ++w) {
            void* mem = nullptr;
            PF_Err err = ctx.gpu_suite->GetGPUWorldData(
                ctx.effect_ref, const_cast<PF_EffectWorld*>(d.worlds[w]), &mem);
            if (err) return err;
            cl_mem m = (cl_mem)mem;
            if (clSetKernelArg(k, arg++, sizeof(cl_mem), &m) != CL_SUCCESS)
                return PF_Err_INTERNAL_STRUCT_DAMAGED;
        }
        const char* vals = (const char*)d.values;
        for (cl_uint v = 0; v < words; ++v) {
            if (clSetKernelArg(k, arg++, 4, vals + v * 4) != CL_SUCCESS) {
                std::fprintf(stderr, "gpu_opencl: %s value arg %u is not a 4-byte scalar\n",
                             d.kernel, v);
                return PF_Err_INTERNAL_STRUCT_DAMAGED;
            }
        }
        if (d.grid_w == 0 || d.grid_h == 0) continue;
        // Round the grid up to 8x8 groups like a real GPU launch: kernels must
        // bounds-check the overhang threads.
        const size_t local[2] = {8, 8};
        const size_t global[2] = {(d.grid_w + 7) / 8 * 8, (d.grid_h + 7) / 8 * 8};
        const cl_int e = clEnqueueNDRangeKernel(queue, k, 2, nullptr, global, local, 0, nullptr,
                                                nullptr);
        if (e != CL_SUCCESS) {
            std::fprintf(stderr, "gpu_opencl: %s enqueue failed (%d)\n", d.kernel, e);
            return PF_Err_INTERNAL_STRUCT_DAMAGED;
        }
    }
    return clFinish(queue) == CL_SUCCESS ? PF_Err_NONE : PF_Err_INTERNAL_STRUCT_DAMAGED;
}

// Host <-> device copies (the neural depth plan's host stage). The rig's worlds are plain cl_mem buffers.
PF_Err GpuReadWorld(const GpuCtx& ctx, const PF_EffectWorld* world, float* out) {
    if (!world || !out) return PF_Err_BAD_CALLBACK_PARAM;
    void* mem = nullptr;
    PF_Err err = ctx.gpu_suite->GetGPUWorldData(ctx.effect_ref, const_cast<PF_EffectWorld*>(world), &mem);
    if (err) return err;
    const size_t row = (size_t)world->width * 16, rb = (size_t)world->rowbytes;
    if (clFinish((cl_command_queue)ctx.queue_pv) != CL_SUCCESS) return PF_Err_INTERNAL_STRUCT_DAMAGED;
    std::string tmp(rb * (size_t)world->height, '\0');
    if (clEnqueueReadBuffer((cl_command_queue)ctx.queue_pv, (cl_mem)mem, CL_TRUE, 0, tmp.size(), &tmp[0], 0, nullptr,
                            nullptr) != CL_SUCCESS)
        return PF_Err_INTERNAL_STRUCT_DAMAGED;
    for (int y = 0; y < world->height; ++y)
        std::memcpy(out + (size_t)y * (size_t)world->width * 4, tmp.data() + (size_t)y * rb, row);
    return PF_Err_NONE;
}

PF_Err GpuWriteWorld(const GpuCtx& ctx, PF_EffectWorld* world, const float* in) {
    if (!world || !in) return PF_Err_BAD_CALLBACK_PARAM;
    void* mem = nullptr;
    PF_Err err = ctx.gpu_suite->GetGPUWorldData(ctx.effect_ref, world, &mem);
    if (err) return err;
    const size_t row = (size_t)world->width * 16, rb = (size_t)world->rowbytes;
    std::string tmp(rb * (size_t)world->height, '\0');
    for (int y = 0; y < world->height; ++y)
        std::memcpy(&tmp[(size_t)y * rb], in + (size_t)y * (size_t)world->width * 4, row);
    if (clEnqueueWriteBuffer((cl_command_queue)ctx.queue_pv, (cl_mem)mem, CL_TRUE, 0, tmp.size(), tmp.data(), 0, nullptr,
                             nullptr) != CL_SUCCESS)
        return PF_Err_INTERNAL_STRUCT_DAMAGED;
    return PF_Err_NONE;
}

PF_Err RenderGpuFramework(const EffectDesc& desc, PF_InData* in_data, PF_OutData* out_data,
                          PF_SmartRenderExtra* extra, const RenderWorlds& w, const Recipe& rec) {
    if (extra->input->what_gpu != PF_GPU_Framework_OPENCL) return PF_Err_UNRECOGNIZED_PARAM_TYPE;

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

    PF_GPUDeviceInfo info;
    AEFX_CLR_STRUCT(info);
    if (!err) ERR(gpu_suite->GetDeviceInfo(in_data->effect_ref, extra->input->device_index, &info));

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
        ctx.device_pv = info.devicePV;
        ctx.queue_pv = info.command_queuePV;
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
