// mrdhost — mock After Effects host (see mock_host.h). Test-only.
#include "mock_host.h"

#if defined(MRD_HOST_METAL)
#include "mock_gpu_metal.h"  // macOS: the GPU worlds are Metal buffers (tests/host/mock_gpu_metal.mm)
#else
#define CL_TARGET_OPENCL_VERSION 120
#include <CL/cl.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

#include "AE_EffectCB.h"
#include "AE_EffectVers.h"
#include "AE_EffectCBSuites.h"
#include "AE_EffectGPUSuites.h"
#include "AE_GeneralPlug.h"
#include "AE_EffectPixelFormat.h"
#include "AE_EffectSuites.h"
#include "SPBasic.h"

namespace mrdhost {

#if defined(MRD_HOST_METAL)
struct MockHost::Cl {  // (the name is the Linux rig's; here: the Metal device + queue)
    void* device = nullptr;
    void* queue = nullptr;
};
constexpr PF_GPU_Framework kGpuFramework = PF_GPU_Framework_METAL;
#else
struct MockHost::Cl {
    cl_platform_id plat = nullptr;
    cl_device_id dev = nullptr;
    cl_context ctx = nullptr;
    cl_command_queue queue = nullptr;
};
constexpr PF_GPU_Framework kGpuFramework = PF_GPU_Framework_OPENCL;
#endif

namespace {

// The SP/PF suites carry no user pointer, so the (single, per-process) mock
// host is reached through this pointer. Test-only code; plugins never see it.
MockHost* g_host = nullptr;

MockHost* H(PF_ProgPtr ref) { return reinterpret_cast<MockHost*>(ref); }

// ---------------------------------------------------------------- trampolines

PF_Err TCheckoutParam(PF_ProgPtr ref, PF_ParamIndex index, A_long what_time, A_long, A_u_long,
                      PF_ParamDef* def) {
    return H(ref)->CbCheckoutParam(index, what_time, def);
}
PF_Err TCheckinParam(PF_ProgPtr ref, PF_ParamDef* def) { return H(ref)->CbCheckinParam(def); }
PF_Err TProgress(PF_ProgPtr ref, A_long cur, A_long total) { return H(ref)->CbProgress(cur, total); }
PF_Err TAbort(PF_ProgPtr ref) { return H(ref)->CbAbort(); }
PF_Err TUpdateParamUI(PF_ProgPtr ref, PF_ParamIndex index, const PF_ParamDef* def) {
    return H(ref)->CbUpdateParamUI(index, def);
}
PF_Err THostResize(A_u_longlong size, PF_Handle* h) { return g_host->CbResizeHandle(size, h); }
PF_Err TAddParam(PF_ProgPtr ref, PF_ParamIndex index, PF_ParamDefPtr def) {
    return H(ref)->CbAddParam(index, def);
}
PF_Err TCheckoutLayer(PF_ProgPtr ref, PF_ParamIndex index, A_long id,
                      const PF_RenderRequest* req, A_long what_time, A_long, A_u_long,
                      PF_CheckoutResult* out) {
    return H(ref)->CbCheckoutLayer(index, id, req, what_time, out);
}
PF_Err TGuidMixIn(PF_ProgPtr ref, A_u_long size, const void* buf) {
    return H(ref)->CbGuidMixIn(size, buf);
}
PF_Err TCheckoutLayerPixels(PF_ProgPtr ref, A_long id, PF_EffectWorld** pixels) {
    return H(ref)->CbCheckoutLayerPixels(id, pixels);
}
PF_Err TCheckinLayerPixels(PF_ProgPtr ref, A_long id) {
    return H(ref)->CbCheckinLayerPixels(id);
}
PF_Err TCheckoutOutput(PF_ProgPtr ref, PF_EffectWorld** out) {
    return H(ref)->CbCheckoutOutput(out);
}

// Handle callbacks (PF_UtilCallbacks host_*_handle) — arbitrary-data params.
PF_Handle THostNew(A_u_longlong size) { return g_host->CbNewHandle((size_t)size); }
void* THostLock(PF_Handle h) { return g_host->CbLockHandle(h); }
void THostUnlock(PF_Handle) {}
void THostDispose(PF_Handle h) { g_host->CbDisposeHandle(h); }
A_u_longlong THostSize(PF_Handle h) { return (A_u_longlong)g_host->CbHandleSize(h); }
PF_Err TRegisterUi(PF_ProgPtr ref, PF_CustomUIInfo* info) { return H(ref)->CbRegisterUi(info); }

int TSprintf(A_char* dst, const A_char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    const int n = std::vsnprintf(dst, PF_MAX_EFFECT_MSG_LEN + 1, fmt, ap);
    va_end(ap);
    return n;
}

// World suite v2 — aegl only calls PF_GetPixelFormat.
PF_Err WNewWorld(PF_ProgPtr, A_long, A_long, PF_Boolean, PF_PixelFormat, PF_EffectWorld*) {
    return PF_Err_UNRECOGNIZED_PARAM_TYPE;  // not part of the surface aegl uses
}
PF_Err WDisposeWorld(PF_ProgPtr, PF_EffectWorld*) { return PF_Err_UNRECOGNIZED_PARAM_TYPE; }
PF_Err WGetPixelFormat(const PF_EffectWorld* w, PF_PixelFormat* fmt) {
    return g_host->CbGetPixelFormat(w, fmt);
}

// GPU device suite v1.
SPAPI PF_Err GDeviceCount(PF_ProgPtr, A_u_long* n) {
    *n = 1;
    return PF_Err_NONE;
}
SPAPI PF_Err GDeviceInfo(PF_ProgPtr ref, A_u_long idx, PF_GPUDeviceInfo* info) {
    return H(ref)->CbGpuDeviceInfo(idx, info);
}
SPAPI PF_Err GNoAccess(PF_ProgPtr, A_u_long) { return PF_Err_NONE; }
SPAPI PF_Err GAllocDev(PF_ProgPtr, A_u_long, size_t, void**) { return PF_Err_UNRECOGNIZED_PARAM_TYPE; }
SPAPI PF_Err GFreeDev(PF_ProgPtr, A_u_long, void*) { return PF_Err_UNRECOGNIZED_PARAM_TYPE; }
SPAPI PF_Err GPurge(PF_ProgPtr, A_u_long, size_t, size_t*) { return PF_Err_UNRECOGNIZED_PARAM_TYPE; }
SPAPI PF_Err GCreateWorld(PF_ProgPtr ref, A_u_long, A_long w, A_long h, PF_RationalScale,
                          PF_Field, PF_PixelFormat fmt, PF_Boolean clear, PF_EffectWorld** out) {
    return H(ref)->CbCreateGpuWorld(w, h, fmt, clear, out);
}
SPAPI PF_Err GDisposeWorld(PF_ProgPtr ref, PF_EffectWorld* w) {
    return H(ref)->CbDisposeGpuWorld(w);
}
SPAPI PF_Err GWorldData(PF_ProgPtr ref, PF_EffectWorld* w, void** mem) {
    return H(ref)->CbGetGpuWorldData(w, mem);
}
SPAPI PF_Err GWorldSize(PF_ProgPtr ref, PF_EffectWorld* w, size_t* bytes) {
    return H(ref)->CbGetGpuWorldSize(w, bytes);
}
SPAPI PF_Err GWorldDevice(PF_ProgPtr, PF_EffectWorld*, A_u_long* idx) {
    *idx = 0;
    return PF_Err_NONE;
}


PF_WorldSuite2 g_world_suite = {WNewWorld, WDisposeWorld, WGetPixelFormat};
// Param utils suite v3: aegl only calls PF_UpdateParamUI (enabled_when rules, the depth AI status, the analysis status line) (the other slots stay null: reaching for one fails loudly).
PF_ParamUtilsSuite3 MakeParamUtils() {
    PF_ParamUtilsSuite3 s;
    std::memset(&s, 0, sizeof(s));
    s.PF_UpdateParamUI = TUpdateParamUI;
    return s;
}
PF_ParamUtilsSuite3 g_param_utils = MakeParamUtils();
PF_GPUDeviceSuite1 g_gpu_suite = {GDeviceCount, GDeviceInfo,  GNoAccess,  GNoAccess,
                                  GAllocDev,    GFreeDev,     GPurge,     GAllocDev,
                                  GFreeDev,     GPurge,       GCreateWorld, GDisposeWorld,
                                  GWorldData,   GWorldSize,   GWorldDevice};

SPAPI SPErr SAcquire(const char* name, int32 version, const void** suite) {
    *suite = g_host->AcquireSuite(name, version);
    return *suite ? kSPNoError : kSPBadParameterError;
}
SPAPI SPErr SRelease(const char*, int32) {
    --g_host->suites_outstanding;
    return kSPNoError;
}
SPAPI SPBoolean SIsEqual(const char* a, const char* b) { return std::strcmp(a, b) == 0; }
SPAPI SPErr SAlloc(size_t, void**) { return kSPBadParameterError; }
SPAPI SPErr SFree(void*) { return kSPBadParameterError; }
SPAPI SPErr SRealloc(void*, size_t, void**) { return kSPBadParameterError; }
SPAPI SPErr SUndefined() { return kSPBadParameterError; }

float Clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }

int BytesPerPixel(PF_PixelFormat f) {
    switch (f) {
        case PF_PixelFormat_ARGB32: return 4;
        case PF_PixelFormat_ARGB64: return 8;
        default: return 16;  // ARGB128 and GPU_BGRA128
    }
}

bool IsEmpty(const PF_LRect& r) { return r.right <= r.left || r.bottom <= r.top; }

PF_LRect Intersect(const PF_LRect& a, const PF_LRect& b) {
    PF_LRect r{a.left > b.left ? a.left : b.left, a.top > b.top ? a.top : b.top,
               a.right < b.right ? a.right : b.right, a.bottom < b.bottom ? a.bottom : b.bottom};
    if (IsEmpty(r)) r = PF_LRect{0, 0, 0, 0};
    return r;
}

}  // namespace

// ============================================================== lifecycle

MockHost::MockHost(EffectMainFn fx) : fx_(fx) {
    g_host = this;
    std::memset(&in_data_, 0, sizeof(in_data_));
    std::memset(&out_data_, 0, sizeof(out_data_));
    utils_ = new _PF_UtilCallbacks;
    std::memset(utils_, 0, sizeof(*utils_));
    utils_->ansi.sprintf = TSprintf;
    utils_->host_new_handle = THostNew;
    utils_->host_lock_handle = THostLock;
    utils_->host_unlock_handle = THostUnlock;
    utils_->host_dispose_handle = THostDispose;
    utils_->host_get_handle_size = THostSize;
    utils_->host_resize_handle = THostResize;
    basic_ = new SPBasicSuite;
    std::memset(basic_, 0, sizeof(*basic_));
    basic_->AcquireSuite = SAcquire;
    basic_->ReleaseSuite = SRelease;
    basic_->IsEqual = SIsEqual;
    basic_->AllocateBlock = SAlloc;
    basic_->FreeBlock = SFree;
    basic_->ReallocateBlock = SRealloc;
    basic_->Undefined = SUndefined;
    PrepInData(nullptr);
}

MockHost::~MockHost() {
    GpuSetdown();
    for (auto& kv : arb_values_) CbDisposeHandle(kv.second);
    arb_values_.clear();
    if (cl_) {
#if defined(MRD_HOST_METAL)
        mtl::Shutdown(cl_->device, cl_->queue);
#else
        if (cl_->queue) clReleaseCommandQueue(cl_->queue);
        if (cl_->ctx) clReleaseContext(cl_->ctx);
#endif
        delete cl_;
    }
    delete utils_;
    delete basic_;
    if (g_host == this) g_host = nullptr;
}

void MockHost::PrepInData(const RenderSpec* spec) {
    PF_InData& d = in_data_;
    d.inter.checkout_param = TCheckoutParam;
    d.inter.checkin_param = TCheckinParam;
    d.inter.progress = TProgress;
    d.inter.abort = TAbort;
    d.inter.add_param = TAddParam;
    d.inter.register_ui = TRegisterUi;
    d.utils = utils_;
    d.effect_ref = reinterpret_cast<PF_ProgPtr>(this);
    d.quality = PF_Quality_HI;
    d.version.major = PF_PLUG_IN_VERSION;
    d.version.minor = PF_PLUG_IN_SUBVERS;
    d.appl_id = 'FXTC';
    d.num_params = NumParams();
    d.time_step = 100;
    d.local_time_step = 100;
    d.time_scale = 2400;
    d.total_time = LayerFrames() * d.time_step;  // the layer's length: a clip's, else a long one
    d.current_time = spec ? spec->frame * d.time_step : 0;
    d.field = PF_Field_FRAME;
    const int den = spec ? spec->ds_den : 1;
    d.downsample_x = PF_RationalScale{1, (A_u_long)den};
    d.downsample_y = PF_RationalScale{1, (A_u_long)den};
    d.pixel_aspect_ratio = PF_RationalScale{1, 1};
    if (spec && spec->a) {
        d.width = spec->a->w * den;
        d.height = spec->a->h * den;
    }
    d.pica_basicP = basic_;
}

PF_Err MockHost::GlobalSetup() {
    PrepInData(nullptr);
    std::memset(&out_data_, 0, sizeof(out_data_));
    const PF_Err err = fx_(PF_Cmd_GLOBAL_SETUP, &in_data_, &out_data_, nullptr, nullptr, nullptr);
    out_flags_ = out_data_.out_flags;
    out_flags2_ = out_data_.out_flags2;
    return err;
}

PF_Err MockHost::ParamsSetup() {
    PrepInData(nullptr);
    std::memset(&out_data_, 0, sizeof(out_data_));
    params_.clear();
    ui_registered_ = false;
    const PF_Err err = fx_(PF_Cmd_PARAMS_SETUP, &in_data_, &out_data_, nullptr, nullptr, nullptr);
    defaults_ = params_;
    if (!err && out_data_.num_params != NumParams()) return PF_Err_INTERNAL_STRUCT_DAMAGED;
    return err;
}

PF_Err MockHost::About(std::string* text) {
    PrepInData(nullptr);
    std::memset(&out_data_, 0, sizeof(out_data_));
    const PF_Err err = fx_(PF_Cmd_ABOUT, &in_data_, &out_data_, nullptr, nullptr, nullptr);
    *text = out_data_.return_msg;
    return err;
}

bool MockHost::GpuSetup(std::string* why) {
    if (!cl_) {
        cl_ = new Cl;
#if defined(MRD_HOST_METAL)
        if (!mtl::Init(&cl_->device, &cl_->queue, why)) return false;
#else
        cl_uint np = 0;
        if (clGetPlatformIDs(1, &cl_->plat, &np) != CL_SUCCESS || np == 0) {
            *why = "no OpenCL platform";
            return false;
        }
        cl_uint nd = 0;
        if (clGetDeviceIDs(cl_->plat, CL_DEVICE_TYPE_ALL, 1, &cl_->dev, &nd) != CL_SUCCESS ||
            nd == 0) {
            *why = "no OpenCL device";
            return false;
        }
        cl_int e = 0;
        cl_->ctx = clCreateContext(nullptr, 1, &cl_->dev, nullptr, nullptr, &e);
        if (e != CL_SUCCESS) {
            *why = "clCreateContext failed";
            return false;
        }
        cl_->queue = clCreateCommandQueue(cl_->ctx, cl_->dev, 0, &e);  // in-order
        if (e != CL_SUCCESS) {
            *why = "clCreateCommandQueue failed";
            return false;
        }
#endif
    }
    PrepInData(nullptr);
    std::memset(&out_data_, 0, sizeof(out_data_));
    PF_GPUDeviceSetupInput in{kGpuFramework, 0};
    PF_GPUDeviceSetupOutput out{nullptr};
    PF_GPUDeviceSetupExtra extra{&in, &out};
    const PF_Err err =
        fx_(PF_Cmd_GPU_DEVICE_SETUP, &in_data_, &out_data_, nullptr, nullptr, &extra);
    gpu_setup_flags2_ = out_data_.out_flags2;
    if (err) {
        *why = "GPU_DEVICE_SETUP returned error " + std::to_string(err) + ": " +
               out_data_.return_msg;
        return false;
    }
    gpu_data_ = out.gpu_data;
    if (!(gpu_setup_flags2_ & PF_OutFlag2_SUPPORTS_GPU_RENDER_F32) || !gpu_data_) {
        *why = "effect declined the GPU device";
        return false;
    }
    return true;
}

void MockHost::GpuSetdown() {
    if (!gpu_data_) return;
    PrepInData(nullptr);
    PF_GPUDeviceSetdownInput in{gpu_data_, kGpuFramework, 0};
    PF_GPUDeviceSetdownExtra extra{&in};
    fx_(PF_Cmd_GPU_DEVICE_SETDOWN, &in_data_, &out_data_, nullptr, nullptr, &extra);
    gpu_data_ = nullptr;
}

void MockHost::SetPoint(int idx, double x_full, double y_full) {
    points_full_res_[idx] = {x_full, y_full};
}

int MockHost::LayerParamIndex() const {
    for (int i = 1; i < NumParams(); ++i) {
        if (Param(i).param_type == PF_Param_LAYER) return i;
    }
    return 0;
}

int MockHost::AuxLayerParamIndex(int k) const {
    int seen = -1;
    for (int i = 1; i < NumParams(); ++i) {
        if (Param(i).param_type != PF_Param_LAYER) continue;
        if (seen == k) return i;
        ++seen;
    }
    return 0;
}

// ============================================================== callbacks

void MockHost::ResetParams() {
    for (auto& kv : arb_values_) CbDisposeHandle(kv.second);
    arb_values_.clear();
    params_ = defaults_;
    points_full_res_.clear();
}

// ---- PF_Cmd_UPDATE_PARAMS_UI / PF_Cmd_USER_CHANGED_PARAM: the host side of the Effect Controls refresh. The effect is
// handed pointers to the current param values (index 0 = a stand-in input layer); each PF_UpdateParamUI it makes is
// recorded (the last ui_flags it set per param, and how often it was called).
// (PF_UpdateParamUI itself: MockHost::CbUpdateParamUI below, shared with the analysis selectors.)

PF_Err MockHost::UiCommand(PF_Cmd cmd, int changed_idx) {
    PrepInData(nullptr);
    std::memset(&out_data_, 0, sizeof(out_data_));
    PF_ParamDef input;
    std::memset(&input, 0, sizeof(input));
    input.param_type = PF_Param_LAYER;
    std::vector<PF_ParamDef*> ptrs((size_t)NumParams());
    ptrs[0] = &input;
    for (int i = 1; i < NumParams(); ++i) ptrs[(size_t)i] = &params_[(size_t)i - 1];
    PF_UserChangedParamExtra changed;
    changed.param_index = changed_idx;
    return fx_(cmd, &in_data_, &out_data_, ptrs.data(), nullptr, cmd == PF_Cmd_USER_CHANGED_PARAM ? (void*)&changed : nullptr);
}

PF_Err MockHost::UpdateParamsUi() { return UiCommand(PF_Cmd_UPDATE_PARAMS_UI, 0); }
PF_Err MockHost::UserChangedParam(int idx) { return UiCommand(PF_Cmd_USER_CHANGED_PARAM, idx); }

PF_Err MockHost::CbRegisterUi(PF_CustomUIInfo* info) {
    // Only the Effect Controls window; nothing for the comp / layer windows.
    if (!info || !(info->events & PF_CustomEFlag_EFFECT)) return PF_Err_BAD_CALLBACK_PARAM;
    ui_registered_ = true;
    return PF_Err_NONE;
}

// ---- the handle table (host_new_handle & co). PF_Handle is a pointer to the
// block pointer on every platform; sizes are tracked here (and leaks counted).
PF_Handle MockHost::CbNewHandle(size_t size) {
    if (alloc_limit && size > alloc_limit) return nullptr;  // out of memory
    PF_Handle h = reinterpret_cast<PF_Handle>(std::malloc(sizeof(void*)));
    if (!h) return nullptr;
    void* block = std::calloc(1, size ? size : 1);
    if (!block) {
        std::free(h);
        return nullptr;
    }
    *reinterpret_cast<void**>(h) = block;
    handles_[h] = size;
    return h;
}

void* MockHost::CbLockHandle(PF_Handle h) {
    if (!handles_.count(h)) {
        ++bad_handle_ops;
        return nullptr;
    }
    return *reinterpret_cast<void**>(h);
}

// host_resize_handle: "Handle Value May Change". The mock always returns a NEW handle (the old one disposed), the
// strictest reading: an effect that keeps using the old handle after a resize is caught (bad_handle_ops).
PF_Err MockHost::CbResizeHandle(A_u_longlong new_size, PF_Handle* h) {
    ++resize_calls;
    if (!h || !handles_.count(*h)) {
        ++bad_handle_ops;
        return PF_Err_BAD_CALLBACK_PARAM;
    }
    if (alloc_limit && new_size > alloc_limit) return PF_Err_OUT_OF_MEMORY;  // the old handle stays valid
    PF_Handle old = *h;
    const size_t old_size = handles_[old];
    PF_Handle fresh = CbNewHandle((size_t)new_size);
    if (!fresh) return PF_Err_OUT_OF_MEMORY;
    std::memcpy(*reinterpret_cast<void**>(fresh), *reinterpret_cast<void**>(old), std::min(old_size, (size_t)new_size));
    CbDisposeHandle(old);
    *h = fresh;
    return PF_Err_NONE;
}

void MockHost::CbDisposeHandle(PF_Handle h) {
    auto it = handles_.find(h);
    if (it == handles_.end()) {
        ++bad_handle_ops;
        std::fprintf(stderr, "mrdhost: dispose of an unknown / already disposed handle\n");
        return;
    }
    std::free(*reinterpret_cast<void**>(h));
    std::free(h);
    handles_.erase(it);
}

size_t MockHost::CbHandleSize(PF_Handle h) {
    auto it = handles_.find(h);
    return it == handles_.end() ? 0 : it->second;
}

size_t MockHost::HandleSize(PF_Handle h) const {
    auto it = handles_.find(h);
    return it == handles_.end() ? 0 : it->second;
}

PF_Err MockHost::ArbCall(int idx, PF_ArbParamsExtra& extra) {
    if (idx < 1 || idx >= NumParams() || Param(idx).param_type != PF_Param_ARBITRARY_DATA) {
        return PF_Err_BAD_CALLBACK_PARAM;
    }
    PrepInData(nullptr);
    std::memset(&out_data_, 0, sizeof(out_data_));
    extra.id = Param(idx).u.arb_d.id;  // the id PF_ADD_PARAM was given: how the effect tells its arb params apart
    extra.padding = 0;
    return fx_(PF_Cmd_ARBITRARY_CALLBACK, &in_data_, &out_data_, nullptr, nullptr, &extra);
}

PF_Err MockHost::ArbNew(int idx, PF_ArbitraryH* out) {
    *out = nullptr;
    PF_ArbParamsExtra e;
    std::memset(&e, 0, sizeof(e));
    e.which_function = PF_Arbitrary_NEW_FUNC;
    e.u.new_func_params.refconPV = Param(idx).u.arb_d.refconPV;
    e.u.new_func_params.arbPH = out;
    return ArbCall(idx, e);
}

PF_Err MockHost::ArbDispose(int idx, PF_ArbitraryH h) {
    PF_ArbParamsExtra e;
    std::memset(&e, 0, sizeof(e));
    e.which_function = PF_Arbitrary_DISPOSE_FUNC;
    e.u.dispose_func_params.refconPV = Param(idx).u.arb_d.refconPV;
    e.u.dispose_func_params.arbH = h;
    return ArbCall(idx, e);
}

PF_Err MockHost::ArbCopy(int idx, PF_ArbitraryH src, PF_ArbitraryH* dst) {
    *dst = nullptr;
    PF_ArbParamsExtra e;
    std::memset(&e, 0, sizeof(e));
    e.which_function = PF_Arbitrary_COPY_FUNC;
    e.u.copy_func_params.refconPV = Param(idx).u.arb_d.refconPV;
    e.u.copy_func_params.src_arbH = src;
    e.u.copy_func_params.dst_arbPH = dst;
    return ArbCall(idx, e);
}

PF_Err MockHost::ArbFlatten(int idx, PF_ArbitraryH h, std::vector<uint8_t>* out) {
    out->clear();
    A_u_long size = 0;
    PF_ArbParamsExtra e;
    std::memset(&e, 0, sizeof(e));
    e.which_function = PF_Arbitrary_FLAT_SIZE_FUNC;
    e.u.flat_size_func_params.refconPV = Param(idx).u.arb_d.refconPV;
    e.u.flat_size_func_params.arbH = h;
    e.u.flat_size_func_params.flat_data_sizePLu = &size;
    PF_Err err = ArbCall(idx, e);
    if (err || size == 0 || size > (1u << 20)) return err ? err : PF_Err_BAD_CALLBACK_PARAM;
    out->assign(size, 0xCD);  // poisoned: the effect must write every byte it promised
    std::memset(&e, 0, sizeof(e));
    e.which_function = PF_Arbitrary_FLATTEN_FUNC;
    e.u.flatten_func_params.refconPV = Param(idx).u.arb_d.refconPV;
    e.u.flatten_func_params.arbH = h;
    e.u.flatten_func_params.buf_sizeLu = size;
    e.u.flatten_func_params.flat_dataPV = out->data();
    return ArbCall(idx, e);
}

PF_Err MockHost::ArbUnflatten(int idx, const void* data, size_t size, PF_ArbitraryH* out) {
    *out = nullptr;
    PF_ArbParamsExtra e;
    std::memset(&e, 0, sizeof(e));
    e.which_function = PF_Arbitrary_UNFLATTEN_FUNC;
    e.u.unflatten_func_params.refconPV = Param(idx).u.arb_d.refconPV;
    e.u.unflatten_func_params.buf_sizeLu = (A_u_long)size;
    e.u.unflatten_func_params.flat_dataPV = data;
    e.u.unflatten_func_params.arbPH = out;
    return ArbCall(idx, e);
}

PF_Err MockHost::ArbInterp(int idx, PF_ArbitraryH left, PF_ArbitraryH right, double t, PF_ArbitraryH* out) {
    *out = nullptr;
    PF_ArbParamsExtra e;
    std::memset(&e, 0, sizeof(e));
    e.which_function = PF_Arbitrary_INTERP_FUNC;
    e.u.interp_func_params.refconPV = Param(idx).u.arb_d.refconPV;
    e.u.interp_func_params.left_arbH = left;
    e.u.interp_func_params.right_arbH = right;
    e.u.interp_func_params.tF = t;
    e.u.interp_func_params.interpPH = out;
    return ArbCall(idx, e);
}

PF_Err MockHost::ArbCompare(int idx, PF_ArbitraryH a, PF_ArbitraryH b, PF_ArbCompareResult* out) {
    PF_ArbParamsExtra e;
    std::memset(&e, 0, sizeof(e));
    e.which_function = PF_Arbitrary_COMPARE_FUNC;
    e.u.compare_func_params.refconPV = Param(idx).u.arb_d.refconPV;
    e.u.compare_func_params.a_arbH = a;
    e.u.compare_func_params.b_arbH = b;
    e.u.compare_func_params.compareP = out;
    return ArbCall(idx, e);
}

PF_Err MockHost::ArbPrint(int idx, PF_ArbitraryH h, bool abbreviated, std::string* out) {
    out->clear();
    A_u_long size = 0;
    PF_ArbParamsExtra e;
    std::memset(&e, 0, sizeof(e));
    e.which_function = PF_Arbitrary_PRINT_SIZE_FUNC;
    e.u.print_size_func_params.refconPV = Param(idx).u.arb_d.refconPV;
    e.u.print_size_func_params.arbH = h;
    e.u.print_size_func_params.print_sizePLu = &size;
    PF_Err err = ArbCall(idx, e);
    if (err || size == 0 || size > (1u << 20)) return err ? err : PF_Err_BAD_CALLBACK_PARAM;
    std::vector<char> buf(size + 1, 'X');  // 'X' fill: an unterminated print is caught
    std::memset(&e, 0, sizeof(e));
    e.which_function = PF_Arbitrary_PRINT_FUNC;
    e.u.print_func_params.refconPV = Param(idx).u.arb_d.refconPV;
    e.u.print_func_params.print_flags = abbreviated ? PF_ArbPrint_ABBREVIATED : PF_ArbPrint_NONE;
    e.u.print_func_params.arbH = h;
    e.u.print_func_params.print_sizeLu = size;
    e.u.print_func_params.print_bufferPC = buf.data();
    err = ArbCall(idx, e);
    buf[size] = '\0';
    if (!err) *out = buf.data();
    return err;
}

PF_Err MockHost::ArbScan(int idx, const std::string& text, PF_ArbitraryH* out) {
    *out = nullptr;
    PF_ArbParamsExtra e;
    std::memset(&e, 0, sizeof(e));
    e.which_function = PF_Arbitrary_SCAN_FUNC;
    e.u.scan_func_params.refconPV = Param(idx).u.arb_d.refconPV;
    e.u.scan_func_params.bufPC = text.c_str();
    e.u.scan_func_params.bytes_to_scanLu = (A_u_long)text.size();
    e.u.scan_func_params.arbPH = out;
    return ArbCall(idx, e);
}

void MockHost::SetArbitrary(int idx, PF_ArbitraryH h) {
    auto it = arb_values_.find(idx);
    if (it != arb_values_.end()) ArbDispose(idx, it->second);
    arb_values_[idx] = h;
}

PF_Err MockHost::CbAddParam(PF_ParamIndex index, PF_ParamDefPtr def) {
    if (index != -1) return PF_Err_BAD_CALLBACK_PARAM;  // aegl always appends
    params_.push_back(*def);
    return PF_Err_NONE;
}

PF_Err MockHost::CbCheckoutParam(PF_ParamIndex index, A_long what_time, PF_ParamDef* def) {
    if (in_ui_) {
        if (index == 0) ++ui_checkouts_;  // the layer (what a UI selector must not render): other params are plain values
        if (index < 0 || index >= NumParams()) return PF_Err_BAD_CALLBACK_PARAM;
        if (index > 0) {  // another param in a UI selector: the working copy ...
            *def = ui_params_[(size_t)index];
            if (def->param_type == PF_Param_ARBITRARY_DATA) {  // ... except that an arbitrary value is the host's committed one
                auto it = arb_values_.find((int)index);
                def->u.arb_d.value = it != arb_values_.end() ? it->second : def->u.arb_d.dephault;
            }
            return PF_Err_NONE;
        }
        // The input layer at `what_time` (layer time): the clip's frame, or black where the host does not render (UPDATE_PARAMS_UI).
        std::memset(def, 0, sizeof(*def));
        def->param_type = PF_Param_LAYER;
        if (in_data_.time_step <= 0 || what_time % in_data_.time_step != 0) return PF_Err_BAD_CALLBACK_PARAM;
        const int f = (int)(what_time / in_data_.time_step);
        if (f == fail_checkout_at) return PF_Err_OUT_OF_MEMORY;
        if (in_update_ui_) {
            PF_EffectWorld* w = NewWorld(layer_w_ / (int)in_data_.downsample_x.den, layer_h_ / (int)in_data_.downsample_x.den,
                                         ui_depth_, false, 3);  // zeros: black
            param_worlds_[w->data] = w;
            def->u.ld = *w;
            return PF_Err_NONE;
        }
        const Image* img = (clip_.frame && f >= 0 && f < clip_.frames) ? clip_.frame(f) : nullptr;
        if (!img) return PF_Err_NONE;  // no pixels at this time: data stays null
        PF_EffectWorld* w = NewWorld(img->w, img->h, ui_depth_, false, 3);
        Upload(w, *img, PF_LRect{0, 0, img->w, img->h});
        param_worlds_[w->data] = w;
        def->u.ld = *w;
        return PF_Err_NONE;
    }
    if (index < 1 || index >= NumParams()) return PF_Err_BAD_CALLBACK_PARAM;
    *def = params_[(size_t)index - 1];
    if (def->param_type == PF_Param_ARBITRARY_DATA) {
        // The host owns the value: the current one if a test set it, else the default
        // PF_ADD_PARAM was given. The effect must copy out of it, never keep or free it.
        auto it = arb_values_.find((int)index);
        def->u.arb_d.value = it != arb_values_.end() ? it->second : def->u.arb_d.dephault;
    }
    if (def->param_type == PF_Param_POINT) {
        const int den = spec_ ? spec_->ds_den : 1;
        double x, y;
        auto it = points_full_res_.find(index);
        if (it != points_full_res_.end()) {
            x = it->second.first / den;
            y = it->second.second / den;
        } else {
            // Defaults are layer percentages (PF_ADD_POINT); values arrive in
            // render-resolution layer pixels (aegl's documented assumption).
            const int w = spec_ && spec_->a ? spec_->a->w : 100;
            const int h = spec_ && spec_->a ? spec_->a->h : 100;
            x = def->u.td.x_dephault / 65536.0 / 100.0 * w;
            y = def->u.td.y_dephault / 65536.0 / 100.0 * h;
        }
        def->u.td.x_value = (PF_Fixed)std::lround(x * 65536.0);
        def->u.td.y_value = (PF_Fixed)std::lround(y * 65536.0);
    }
    return PF_Err_NONE;
}

// The input "clip" at `d` frames from the current one: the current frame
// shifted by (2d, d) render px, wrapping around (so content survives any
// distance), and dimmed by 3% per frame of distance down to 50% (never
// brightened: 8/16-bit inputs would clip what 32f keeps) — deterministic
// motion + flicker for TimeOps.
static Image TimeShifted(const Image& a, int d) {
    Image o(a.w, a.h);
    const float k = std::max(0.5f, 1.f - 0.03f * (float)std::abs(d));
    for (int y = 0; y < a.h; ++y)
        for (int x = 0; x < a.w; ++x) {
            const int sx = ((x - 2 * d) % a.w + a.w) % a.w, sy = ((y - d) % a.h + a.h) % a.h;
            const float* s = a.at(sx, sy);
            float* q = o.at(x, y);
            q[0] = s[0] * k;
            q[1] = s[1] * k;
            q[2] = s[2] * k;
            q[3] = s[3];
        }
    return o;
}

PF_Err MockHost::CbCheckoutLayer(PF_ParamIndex index, A_long id, const PF_RenderRequest* req,
                                 A_long what_time, PF_CheckoutResult* out) {
    if (!spec_) return PF_Err_BAD_CALLBACK_PARAM;
    if (id < 0 || checkouts_.count(id)) return PF_Err_BAD_CALLBACK_PARAM;  // ids must be unique
    const Image* img = nullptr;
    if (index == 0) {
        img = spec_->a;
        const A_long dt = what_time - in_data_.current_time;
        if (dt != 0) ++frame_checkouts_;
        if (img && dt != 0 && in_data_.time_step > 0) {
            if (dt % in_data_.time_step != 0) return PF_Err_BAD_CALLBACK_PARAM;  // whole frames only
            const int fr = spec_->frame + (int)(dt / in_data_.time_step);
            if (clip_.frame && fr >= 0 && fr < clip_.frames) {  // a clip: the layer's own picture at that frame
                const Image* ci = clip_.frame(fr);
                img = ci;
            } else if (clip_.frame) {
                img = nullptr;  // outside the clip: no pixels
            } else {
                frame_imgs_[id] = TimeShifted(*img, (int)(dt / in_data_.time_step));
                img = &frame_imgs_[id];
            }
        }
    } else if (index == LayerParamIndex()) {
        img = spec_->b;  // null when disconnected
    } else if (index == AuxLayerParamIndex(0)) {
        img = spec_->aux[0];
    } else if (index == AuxLayerParamIndex(1)) {
        img = spec_->aux[1];
    } else {
        return PF_Err_BAD_CALLBACK_PARAM;
    }
    if (index != 0 && img) {  // layer params at other times: the same deterministic clip motion
        const A_long dt = what_time - in_data_.current_time;
        if (dt != 0 && in_data_.time_step > 0) {
            if (dt % in_data_.time_step != 0) return PF_Err_BAD_CALLBACK_PARAM;
            frame_imgs_[id] = TimeShifted(*img, (int)(dt / in_data_.time_step));
            img = &frame_imgs_[id];
        }
    }
    std::memset(out, 0, sizeof(*out));
    out->par = PF_RationalScale{1, 1};
    Checkout c{(int)index, img, PF_LRect{0, 0, 0, 0}};
    if (img) {
        const PF_LRect bounds{0, 0, img->w, img->h};
        c.rect = Intersect(req->rect, bounds);
        out->result_rect = c.rect;
        out->max_result_rect = bounds;
        out->ref_width = img->w * spec_->ds_den;
        out->ref_height = img->h * spec_->ds_den;
    }
    checkouts_[id] = c;
    return PF_Err_NONE;
}

PF_Err MockHost::CbGuidMixIn(A_u_long size, const void* buf) {
    if (!(out_flags2_ & PF_OutFlag2_I_MIX_GUID_DEPENDENCIES)) {
        return PF_Err_BAD_CALLBACK_PARAM;  // AE rejects this pairing (seen in-host)
    }
    if (!buf || size == 0) return PF_Err_BAD_CALLBACK_PARAM;
    guid_mixed_ = true;
    guid_bytes_.insert(guid_bytes_.end(), static_cast<const uint8_t*>(buf), static_cast<const uint8_t*>(buf) + size);
    return PF_Err_NONE;
}

PF_Err MockHost::CbCheckoutLayerPixels(A_long id, PF_EffectWorld** pixels) {
    *pixels = nullptr;
    auto it = checkouts_.find(id);
    if (it == checkouts_.end()) return PF_Err_BAD_CALLBACK_PARAM;
    if (layer_worlds_.count(id)) {
        *pixels = layer_worlds_[id];
        return PF_Err_NONE;
    }
    const Checkout& c = it->second;
    if (!c.img || IsEmpty(c.rect)) return PF_Err_NONE;  // nothing to hand out
    PF_EffectWorld* w = NewWorld(c.rect.right - c.rect.left, c.rect.bottom - c.rect.top,
                                 spec_->depth, spec_->gpu, 3);
    Upload(w, *c.img, c.rect);
    layer_worlds_[id] = w;
    *pixels = w;
    return PF_Err_NONE;
}

PF_Err MockHost::CbCheckinLayerPixels(A_long id) {
    auto it = layer_worlds_.find(id);
    if (it != layer_worlds_.end()) {
        FreeWorld(it->second);
        layer_worlds_.erase(it);
    }
    return PF_Err_NONE;
}

PF_Err MockHost::CbCheckoutOutput(PF_EffectWorld** out) {
    if (!output_world_) {
        output_world_ = NewWorld(output_rect_.right - output_rect_.left,
                                 output_rect_.bottom - output_rect_.top, spec_->depth,
                                 spec_->gpu, 5);
        FillSentinel(output_world_);  // catches pixels the effect never writes
    }
    *out = output_world_;
    return PF_Err_NONE;
}

PF_Err MockHost::CbGetPixelFormat(const PF_EffectWorld* w, PF_PixelFormat* fmt) {
    auto it = worlds_.find(const_cast<PF_EffectWorld*>(w));
    if (it == worlds_.end() && w && w->data) {  // a copy of a checked-out world (PF_ParamDef::u.ld): found by its pixels
        auto pw = param_worlds_.find(w->data);
        if (pw != param_worlds_.end()) it = worlds_.find(pw->second);
    }
    if (it == worlds_.end()) return PF_Err_BAD_CALLBACK_PARAM;
    *fmt = it->second.format;
    return PF_Err_NONE;
}

PF_Err MockHost::CbCheckinParam(PF_ParamDef* def) {
    if (def && def->param_type == PF_Param_LAYER && def->u.ld.data) {
        auto it = param_worlds_.find(def->u.ld.data);
        if (it != param_worlds_.end()) {
            FreeWorld(it->second);
            param_worlds_.erase(it);
        } else {
            ++bad_handle_ops;  // a checkin of something never checked out
        }
    }
    if (in_ui_ && ui_checkouts_ > 0 && def && def->param_type == PF_Param_LAYER && !def->u.ld.data) {
        // a layer without pixels: nothing held
    }
    return PF_Err_NONE;
}

PF_Err MockHost::CbProgress(A_long current, A_long total) {
    ++progress_calls;
    if (on_progress && on_progress((int)current, (int)total)) return PF_Interrupt_CANCEL;
    return PF_Err_NONE;
}

PF_Err MockHost::CbAbort() { return PF_Err_NONE; }

PF_Err MockHost::CbUpdateParamUI(PF_ParamIndex index, const PF_ParamDef* def) {
    if (index < 1 || index >= NumParams() || !def) return PF_Err_BAD_CALLBACK_PARAM;
    ++param_updates;
    if (fail_param_ui) return PF_Err_OUT_OF_MEMORY;
    // Recorded for the enabled_when / depth AI status checks (the last ui_flags and name set per param).
    ++ui_updates_;
    ui_flags_[index] = def->ui_flags;
    ui_names_[index] = def->PF_DEF_NAME;
    // Cosmetic only (AE_EffectSuites.h): the name and PF_PUI_DISABLED; nothing else of the def is taken.
    PF_ParamDef& p = params_[(size_t)index - 1];
    std::memcpy(p.PF_DEF_NAME, def->PF_DEF_NAME, sizeof(p.PF_DEF_NAME));
    p.ui_flags = (p.ui_flags & ~(A_long)PF_PUI_DISABLED) | (def->ui_flags & PF_PUI_DISABLED);
    if (in_ui_ && index < (PF_ParamIndex)ui_params_.size()) {
        std::memcpy(ui_params_[(size_t)index].PF_DEF_NAME, def->PF_DEF_NAME, sizeof(p.PF_DEF_NAME));
        ui_params_[(size_t)index].ui_flags = p.ui_flags;
    }
    return PF_Err_NONE;
}

PF_Err MockHost::CbGpuDeviceInfo(A_u_long device_index, PF_GPUDeviceInfo* info) {
    if (device_index != 0 || !cl_) return PF_Err_BAD_CALLBACK_PARAM;
    std::memset(info, 0, sizeof(*info));
    info->device_framework = kGpuFramework;
    info->compatibleB = true;
#if defined(MRD_HOST_METAL)
    info->devicePV = cl_->device;
    info->command_queuePV = cl_->queue;
#else
    info->platformPV = cl_->plat;
    info->devicePV = cl_->dev;
    info->contextPV = cl_->ctx;
    info->command_queuePV = cl_->queue;
#endif
    return PF_Err_NONE;
}

PF_Err MockHost::CbCreateGpuWorld(A_long w, A_long h, PF_PixelFormat fmt, PF_Boolean clear,
                                  PF_EffectWorld** out) {
    if (fmt != PF_PixelFormat_GPU_BGRA128 || w <= 0 || h <= 0) return PF_Err_BAD_CALLBACK_PARAM;
    PF_EffectWorld* world = NewWorld(w, h, Depth::k32, true, 1);
    worlds_[world].owned_by_effect = true;
    if (clear) {
        const size_t bytes = (size_t)world->rowbytes * world->height;
#if defined(MRD_HOST_METAL)
        std::memset(mtl::Contents(worlds_[world].cl_mem), 0, bytes);
#else
        const float zero = 0.f;
        clEnqueueFillBuffer(cl_->queue, (cl_mem)worlds_[world].cl_mem, &zero, sizeof(zero), 0,
                            bytes, 0, nullptr, nullptr);
        clFinish(cl_->queue);
#endif
    } else {
        FillSentinel(world);  // uninitialized scratch must never be read
    }
    ++gpu_worlds_outstanding;
    *out = world;
    return PF_Err_NONE;
}

PF_Err MockHost::CbDisposeGpuWorld(PF_EffectWorld* w) {
    auto it = worlds_.find(w);
    if (it == worlds_.end() || !it->second.owned_by_effect) return PF_Err_BAD_CALLBACK_PARAM;
    FreeWorld(w);
    --gpu_worlds_outstanding;
    return PF_Err_NONE;
}

PF_Err MockHost::CbGetGpuWorldData(PF_EffectWorld* w, void** mem) {
    auto it = worlds_.find(w);
    if (it == worlds_.end() || !it->second.gpu) return PF_Err_BAD_CALLBACK_PARAM;
    *mem = it->second.cl_mem;
    return PF_Err_NONE;
}

PF_Err MockHost::CbGetGpuWorldSize(PF_EffectWorld* w, size_t* bytes) {
    auto it = worlds_.find(w);
    if (it == worlds_.end() || !it->second.gpu) return PF_Err_BAD_CALLBACK_PARAM;
    *bytes = (size_t)w->rowbytes * w->height;
    return PF_Err_NONE;
}

// AEGP suites for an effect's layer-span query (aegl QueryLayerSpan): only the three calls it makes. Times in layer
// time at 3000 units / s while in_data uses 2400 (time_step 100 = 1/24 s): frames x 125.
static A_Err TGetEffectLayer(PF_ProgPtr, AEGP_LayerH* layer) {
    *layer = reinterpret_cast<AEGP_LayerH>(static_cast<intptr_t>(0x10));
    return A_Err_NONE;
}
static A_Err TGetLayerInPoint(AEGP_LayerH, AEGP_LTimeMode mode, A_Time* t) {
    if (mode != AEGP_LTimeMode_LayerTime || !g_host || g_host->layer_span_in < 0) return A_Err_GENERIC;
    t->value = g_host->layer_span_in * 125 + g_host->layer_span_in_off;
    t->scale = 3000;
    return A_Err_NONE;
}
static A_Err TGetLayerDuration(AEGP_LayerH, AEGP_LTimeMode mode, A_Time* t) {
    if (mode != AEGP_LTimeMode_LayerTime || !g_host || g_host->layer_span_in < 0) return A_Err_GENERIC;
    t->value = g_host->layer_span_dur * 125;
    t->scale = 3000;
    return A_Err_NONE;
}
static AEGP_PFInterfaceSuite1 MakePfInterface() {
    AEGP_PFInterfaceSuite1 s;
    std::memset(&s, 0, sizeof(s));
    s.AEGP_GetEffectLayer = TGetEffectLayer;
    return s;
}
static AEGP_LayerSuite9 MakeLayerSuite() {
    AEGP_LayerSuite9 s;
    std::memset(&s, 0, sizeof(s));
    s.AEGP_GetLayerInPoint = TGetLayerInPoint;
    s.AEGP_GetLayerDuration = TGetLayerDuration;
    return s;
}
static const AEGP_PFInterfaceSuite1 g_pf_interface = MakePfInterface();
static const AEGP_LayerSuite9 g_layer_suite = MakeLayerSuite();

const void* MockHost::AcquireSuite(const char* name, int32_t version) {
    const void* s = nullptr;
    if (layer_span_in >= 0 && !std::strcmp(name, kAEGPPFInterfaceSuite) && version == kAEGPPFInterfaceSuiteVersion1) {
        s = &g_pf_interface;
        ++aegp_acquires;
    } else if (layer_span_in >= 0 && !std::strcmp(name, kAEGPLayerSuite) && version == kAEGPLayerSuiteVersion9) {
        s = &g_layer_suite;
        ++aegp_acquires;
    } else if (!std::strcmp(name, kPFWorldSuite) && version == kPFWorldSuiteVersion2) {
        s = &g_world_suite;
    } else if (!std::strcmp(name, kPFGPUDeviceSuite) && version == kPFGPUDeviceSuiteVersion1) {
        s = &g_gpu_suite;
    } else if (!std::strcmp(name, kPFParamUtilsSuite) && version == kPFParamUtilsSuiteVersion3) {
        s = &g_param_utils;
    }
    if (s) ++suites_outstanding;
    return s;
}

// ============================================================== worlds

PF_EffectWorld* MockHost::NewWorld(int w, int h, Depth depth, bool gpu, int pad_px) {
    PF_EffectWorld* world = new PF_EffectWorld;
    std::memset(world, 0, sizeof(*world));
    WorldInfo info;
    info.gpu = gpu;
    info.cl_mem = nullptr;
    info.owned_by_effect = false;
    if (gpu) {
        info.format = PF_PixelFormat_GPU_BGRA128;
    } else {
        info.format = depth == Depth::k8    ? PF_PixelFormat_ARGB32
                      : depth == Depth::k16 ? PF_PixelFormat_ARGB64
                                            : PF_PixelFormat_ARGB128;
    }
    // Padded rows on purpose: every effect must honor rowbytes/pitch.
    const int bpp = BytesPerPixel(info.format);
    world->width = w;
    world->height = h;
    world->rowbytes = (w + pad_px) * bpp;
    world->pix_aspect_ratio = PF_RationalScale{1, 1};
    world->extent_hint = PF_UnionableRect{0, 0, w, h};
    if (depth == Depth::k16 && !gpu) world->world_flags = PF_WorldFlag_DEEP;
    const size_t bytes = (size_t)world->rowbytes * (size_t)(h > 0 ? h : 1);
    if (gpu) {
#if defined(MRD_HOST_METAL)
        info.cl_mem = mtl::NewBuffer(cl_->device, bytes);
        if (!info.cl_mem) std::fprintf(stderr, "mrdhost: newBufferWithLength failed\n");
#else
        cl_int e = 0;
        info.cl_mem = clCreateBuffer(cl_->ctx, CL_MEM_READ_WRITE, bytes, nullptr, &e);
        if (e != CL_SUCCESS) std::fprintf(stderr, "mrdhost: clCreateBuffer failed (%d)\n", e);
#endif
        world->data = nullptr;  // GPU worlds are reached via GetGPUWorldData only
    } else {
        info.cpu.assign(bytes, 0);
        world->data = reinterpret_cast<PF_PixelPtr>(info.cpu.data());
    }
    worlds_[world] = std::move(info);
    if (!gpu) world->data = reinterpret_cast<PF_PixelPtr>(worlds_[world].cpu.data());
    return world;
}

void MockHost::FreeWorld(PF_EffectWorld* w) {
    auto it = worlds_.find(w);
    if (it == worlds_.end()) return;
#if defined(MRD_HOST_METAL)
    if (it->second.cl_mem) {
        mtl::Sync(cl_->queue);  // work encoded against the buffer may still be in flight
        mtl::FreeBuffer(it->second.cl_mem);
    }
#else
    if (it->second.cl_mem) clReleaseMemObject((cl_mem)it->second.cl_mem);
#endif
    worlds_.erase(it);
    delete w;
}

void MockHost::Upload(PF_EffectWorld* w, const Image& src, PF_LRect r) {
    WorldInfo& info = worlds_[w];
    const int W = w->width, Hh = w->height;
    if (info.gpu) {
        std::vector<float> buf((size_t)w->rowbytes / 4 * Hh,
                               std::numeric_limits<float>::quiet_NaN());
        const int pitch = w->rowbytes / 16;
        for (int y = 0; y < Hh; ++y)
            for (int x = 0; x < W; ++x) {
                const float* p = src.at(r.left + x, r.top + y);
                float* q = &buf[((size_t)y * pitch + x) * 4];
                q[0] = p[2];  // BGRA
                q[1] = p[1];
                q[2] = p[0];
                q[3] = p[3];
            }
#if defined(MRD_HOST_METAL)
        std::memcpy(mtl::Contents(info.cl_mem), buf.data(), buf.size() * sizeof(float));
#else
        clEnqueueWriteBuffer(cl_->queue, (cl_mem)info.cl_mem, CL_TRUE, 0,
                             buf.size() * sizeof(float), buf.data(), 0, nullptr, nullptr);
#endif
        return;
    }
    for (int y = 0; y < Hh; ++y) {
        uint8_t* row = info.cpu.data() + (size_t)y * w->rowbytes;
        for (int x = 0; x < W; ++x) {
            const float* p = src.at(r.left + x, r.top + y);
            // AE CPU layout: ARGB.
            const float argb[4] = {p[3], p[0], p[1], p[2]};
            if (info.format == PF_PixelFormat_ARGB32) {
                for (int c = 0; c < 4; ++c)
                    row[x * 4 + c] = (uint8_t)std::lround(Clamp01(argb[c]) * 255.f);
            } else if (info.format == PF_PixelFormat_ARGB64) {
                uint16_t* q = reinterpret_cast<uint16_t*>(row) + x * 4;
                for (int c = 0; c < 4; ++c)
                    q[c] = (uint16_t)std::lround(Clamp01(argb[c]) * 32768.f);
            } else {
                float* q = reinterpret_cast<float*>(row) + x * 4;
                for (int c = 0; c < 4; ++c) q[c] = argb[c];
            }
        }
    }
}

void MockHost::FillSentinel(PF_EffectWorld* w) {
    WorldInfo& info = worlds_[w];
    if (info.gpu) {
        const float nan = std::numeric_limits<float>::quiet_NaN();
#if defined(MRD_HOST_METAL)
        float* f = static_cast<float*>(mtl::Contents(info.cl_mem));
        for (size_t i = 0; i < (size_t)w->rowbytes * w->height / sizeof(float); ++i) f[i] = nan;
#else
        clEnqueueFillBuffer(cl_->queue, (cl_mem)info.cl_mem, &nan, sizeof(nan), 0,
                            (size_t)w->rowbytes * w->height, 0, nullptr, nullptr);
        clFinish(cl_->queue);
#endif
        return;
    }
    if (info.format == PF_PixelFormat_ARGB128) {
        float* f = reinterpret_cast<float*>(info.cpu.data());
        for (size_t i = 0; i < info.cpu.size() / 4; ++i)
            f[i] = std::numeric_limits<float>::quiet_NaN();
    } else {
        // 16-bit 0xCDCD = 52685 > 32768 is an impossible AE value (Download
        // maps it to NaN); 8-bit 0xCD is merely suspicious.
        std::memset(info.cpu.data(), 0xCD, info.cpu.size());
    }
}

Image MockHost::Download(PF_EffectWorld* w) {
    WorldInfo& info = worlds_[w];
    Image img(w->width, w->height);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    if (info.gpu) {
        std::vector<float> buf((size_t)w->rowbytes / 4 * w->height);
#if defined(MRD_HOST_METAL)
        mtl::Sync(cl_->queue);  // the effect's GpuRun commits without waiting
        std::memcpy(buf.data(), mtl::Contents(info.cl_mem), buf.size() * sizeof(float));
#else
        clEnqueueReadBuffer(cl_->queue, (cl_mem)info.cl_mem, CL_TRUE, 0,
                            buf.size() * sizeof(float), buf.data(), 0, nullptr, nullptr);
#endif
        const int pitch = w->rowbytes / 16;
        for (int y = 0; y < w->height; ++y)
            for (int x = 0; x < w->width; ++x) {
                const float* q = &buf[((size_t)y * pitch + x) * 4];
                float* p = img.at(x, y);
                p[0] = q[2];
                p[1] = q[1];
                p[2] = q[0];
                p[3] = q[3];
            }
        return img;
    }
    for (int y = 0; y < w->height; ++y) {
        const uint8_t* row = info.cpu.data() + (size_t)y * w->rowbytes;
        for (int x = 0; x < w->width; ++x) {
            float argb[4];
            if (info.format == PF_PixelFormat_ARGB32) {
                for (int c = 0; c < 4; ++c) argb[c] = row[x * 4 + c] / 255.f;
            } else if (info.format == PF_PixelFormat_ARGB64) {
                const uint16_t* q = reinterpret_cast<const uint16_t*>(row) + x * 4;
                for (int c = 0; c < 4; ++c) argb[c] = q[c] > 32768 ? nan : q[c] / 32768.f;
            } else {
                const float* q = reinterpret_cast<const float*>(row) + x * 4;
                for (int c = 0; c < 4; ++c) argb[c] = q[c];
            }
            float* p = img.at(x, y);
            p[0] = argb[1];
            p[1] = argb[2];
            p[2] = argb[3];
            p[3] = argb[0];
        }
    }
    return img;
}

// ============================================================== render

RenderResult MockHost::Render(const RenderSpec& spec) {
    RenderResult res;
    spec_ = &spec;
    checkouts_.clear();
    frame_imgs_.clear();
    guid_mixed_ = false;
    guid_bytes_.clear();
    frame_checkouts_ = 0;
    PrepInData(&spec);
    std::memset(&out_data_, 0, sizeof(out_data_));

    if (spec.gpu && !gpu_data_) {
        res.err = PF_Err_BAD_CALLBACK_PARAM;
        res.msg = "GPU render requested without a successful GpuSetup";
        spec_ = nullptr;
        return res;
    }

    PF_PreRenderInput pin;
    std::memset(&pin, 0, sizeof(pin));
    pin.output_request.rect = spec.request;
    pin.output_request.field = PF_Field_FRAME;
    pin.output_request.channel_mask = PF_ChannelMask_ARGB;
    pin.bitdepth = spec.gpu ? 32 : (short)spec.depth;
    pin.gpu_data = spec.gpu ? gpu_data_ : nullptr;
    pin.what_gpu = spec.gpu ? kGpuFramework : PF_GPU_Framework_NONE;
    pin.device_index = 0;
    PF_PreRenderOutput pout;
    std::memset(&pout, 0, sizeof(pout));
    PF_PreRenderCallbacks pcb{TCheckoutLayer, TGuidMixIn};
    PF_PreRenderExtra pex{&pin, &pout, &pcb};

    res.err = fx_(PF_Cmd_SMART_PRE_RENDER, &in_data_, &out_data_, nullptr, nullptr, &pex);
    res.result_rect = pout.result_rect;
    res.max_result_rect = pout.max_result_rect;
    res.gpu_possible = (pout.flags & PF_RenderOutputFlag_GPU_RENDER_POSSIBLE) != 0;
    res.guid_mixed = guid_mixed_;
    res.guid = guid_bytes_;
    res.frame_checkouts = frame_checkouts_;
    // AE's own verification (in-host report 2026-10-04): an effect that declares
    // I_MIX_GUID_DEPENDENCIES must call GuidMixInPtr in EVERY SMART_PRE_RENDER,
    // not only when its output happens to depend on time.
    if (!res.err && (out_flags2_ & PF_OutFlag2_I_MIX_GUID_DEPENDENCIES) && !guid_mixed_) {
        res.err = PF_Err_BAD_CALLBACK_PARAM;
        res.msg = "I_MIX_GUID_DEPENDENCIES effect missing call to GuidMixInPtr during SMART_PRE_RENDER";
        if (pout.pre_render_data && pout.delete_pre_render_data_func)
            pout.delete_pre_render_data_func(pout.pre_render_data);
        spec_ = nullptr;
        return res;
    }
    if (res.err) {
        res.msg = std::string("PRE_RENDER failed: ") + out_data_.return_msg;
        if (pout.pre_render_data && pout.delete_pre_render_data_func)
            pout.delete_pre_render_data_func(pout.pre_render_data);
        spec_ = nullptr;
        return res;
    }
    if (spec.gpu && !res.gpu_possible) {
        res.err = PF_Err_BAD_CALLBACK_PARAM;
        res.msg = "PRE_RENDER did not set GPU_RENDER_POSSIBLE";
    }
    if (spec.pre_render_only) {
        if (pout.pre_render_data && pout.delete_pre_render_data_func)
            pout.delete_pre_render_data_func(pout.pre_render_data);
        spec_ = nullptr;
        return res;
    }

    output_rect_ = pout.result_rect;
    output_world_ = nullptr;
    if (!res.err && !IsEmpty(output_rect_)) {
        PF_SmartRenderInput sin;
        std::memset(&sin, 0, sizeof(sin));
        sin.output_request = pin.output_request;
        sin.bitdepth = pin.bitdepth;
        sin.pre_render_data = pout.pre_render_data;
        sin.gpu_data = pin.gpu_data;
        sin.what_gpu = pin.what_gpu;
        sin.device_index = 0;
        PF_SmartRenderCallbacks scb{TCheckoutLayerPixels, TCheckinLayerPixels, TCheckoutOutput};
        PF_SmartRenderExtra sex{&sin, &scb};
        res.err = fx_(spec.gpu ? PF_Cmd_SMART_RENDER_GPU : PF_Cmd_SMART_RENDER, &in_data_,
                      &out_data_, nullptr, nullptr, &sex);
        if (res.err) res.msg = std::string("SMART_RENDER failed: ") + out_data_.return_msg;
        if (output_world_) {
            res.img = Download(output_world_);
        } else if (!res.err) {
            res.err = PF_Err_INTERNAL_STRUCT_DAMAGED;
            res.msg = "effect never checked out its output";
        }
    }

    for (auto& kv : layer_worlds_) FreeWorld(kv.second);
    layer_worlds_.clear();
    frame_imgs_.clear();
    if (output_world_) FreeWorld(output_world_);
    output_world_ = nullptr;
    if (pout.pre_render_data && pout.delete_pre_render_data_func)
        pout.delete_pre_render_data_func(pout.pre_render_data);
    spec_ = nullptr;
    return res;
}

// ============================================================== UI-thread selectors

void MockHost::PrepUiInData(int frame, int ds_den) {
    PrepInData(nullptr);
    PF_InData& d = in_data_;
    d.current_time = frame * d.time_step;
    if (clip_.frames > 0) d.total_time = clip_.frames * d.time_step;
    d.width = layer_w_;
    d.height = layer_h_;
    d.downsample_x = PF_RationalScale{1, (A_u_long)ds_den};
    d.downsample_y = PF_RationalScale{1, (A_u_long)ds_den};
}

UiResult MockHost::RunUi(PF_Cmd cmd, void* extra, bool update_ui, int frame, int ds_den) {
    UiResult res;
    const int n = NumParams();
    // The working copy: every param's definition, arbitrary values copied through the effect's COPY callback.
    ui_params_.assign((size_t)n, PF_ParamDef());
    std::memset(ui_params_.data(), 0, sizeof(PF_ParamDef) * (size_t)n);
    ui_params_[0].param_type = PF_Param_LAYER;
    for (int i = 1; i < n; ++i) {
        ui_params_[(size_t)i] = params_[(size_t)i - 1];
        if (ui_params_[(size_t)i].param_type == PF_Param_ARBITRARY_DATA) {
            auto it = arb_values_.find(i);
            PF_ArbitraryH src = it != arb_values_.end() ? it->second : ui_params_[(size_t)i].u.arb_d.dephault;
            PF_ArbitraryH cp = nullptr;
            ArbCopy(i, src, &cp);
            if (update_ui && update_ui_null_arb) {
                if (cp) ArbDispose(i, cp);
                cp = nullptr;
            }
            ui_params_[(size_t)i].u.arb_d.value = cp;
            ui_params_[(size_t)i].uu.change_flags = 0;
        }
        ui_params_[(size_t)i].uu.change_flags = 0;
    }
    std::vector<PF_ParamDef*> ptrs((size_t)n);
    for (int i = 0; i < n; ++i) ptrs[(size_t)i] = &ui_params_[(size_t)i];
    PrepUiInData(frame, ds_den);
    std::memset(&out_data_, 0, sizeof(out_data_));
    in_ui_ = true;
    in_update_ui_ = update_ui;
    ui_checkouts_ = 0;
    res.err = fx_(cmd, &in_data_, &out_data_, ptrs.data(), nullptr, extra);
    in_ui_ = false;
    in_update_ui_ = false;
    res.param_checkouts = ui_checkouts_;
    res.checkouts_open = (int)param_worlds_.size();
    for (auto& kv : param_worlds_) FreeWorld(kv.second);  // an effect that forgot a checkin must not leak into the next test
    param_worlds_.clear();
    res.out_flags = out_data_.out_flags;
    res.message = (out_data_.out_flags & PF_OutFlag_DISPLAY_ERROR_MESSAGE) != 0;
    res.msg = out_data_.return_msg;
    // Adopt what the effect flagged CHANGED_VALUE (UPDATE_PARAMS_UI may not change values: its flags are ignored there).
    for (int i = 1; i < n; ++i) {
        PF_ParamDef& u = ui_params_[(size_t)i];
        const bool changed = !update_ui && !res.err && (u.uu.change_flags & PF_ChangeFlag_CHANGED_VALUE);
        if (u.param_type == PF_Param_ARBITRARY_DATA) {
            if (changed) {
                PF_ArbitraryH cp = nullptr;
                if (ArbCopy(i, u.u.arb_d.value, &cp) == PF_Err_NONE && cp) SetArbitrary(i, cp);
            }
            if (u.u.arb_d.value) ArbDispose(i, u.u.arb_d.value);  // the working copy (as resized by the effect, if it was)
        } else if (changed) {
            PF_ParamDef& p = params_[(size_t)i - 1];
            p.u = u.u;  // the value (names / UI flags travel through PF_UpdateParamUI only)
        }
    }
    ui_params_.clear();
    return res;
}

UiResult MockHost::PressButton(int param_index, int frame, int ds_den) {
    PF_UserChangedParamExtra extra;
    std::memset(&extra, 0, sizeof(extra));
    extra.param_index = param_index;
    return RunUi(PF_Cmd_USER_CHANGED_PARAM, &extra, false, frame, ds_den);
}

UiResult MockHost::UpdateParamsUi(int frame, int ds_den) {
    return RunUi(PF_Cmd_UPDATE_PARAMS_UI, nullptr, true, frame, ds_den);
}

}  // namespace mrdhost
