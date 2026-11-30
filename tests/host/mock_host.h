// mrdhost — a minimal mock After Effects host for the Linux verification rig.
//
// Drives a plugin's REAL EffectMain (generated registration.cpp + aegl
// dispatch + the effect's render/gpu code) through the SmartFX lifecycle:
// GLOBAL_SETUP, PARAMS_SETUP, GPU_DEVICE_SETUP, SMART_PRE_RENDER and
// SMART_RENDER / SMART_RENDER_GPU. It fakes exactly the host surface aegl
// touches (param checkout, layer checkout, world + GPU device suites) and
// nothing more; anything else an effect reaches for fails loudly.
//
// GPU renders run on OpenCL (the kernel system's OpenCL expansion of the same
// single-source .kernel file) via tests/host/gpu_opencl.cpp, which stands in
// for aegl/src/gpu_metal.mm in the rig build. POCL provides a CPU device, so
// this needs no GPU.
//
// Coordinates: layers sit at (0,0) of the effect's layer space, exactly like a
// real layer's own coordinate frame; requests/results are in render pixels.
// Time: the input at the current time is RenderSpec::a; checked out d frames
// away (TimeOp effects) it is `a` shifted by (2d, d) px (wrapping) and dimmed
// by 3% per frame of distance, so TimeOps see deterministic motion and flicker while every
// other effect's frame-time checks stay unaffected.
// Test-only code — never linked into a shipped plugin.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "aegl/aegl.h"

namespace mrdhost {

using EffectMainFn = PF_Err (*)(PF_Cmd, PF_InData*, PF_OutData*, PF_ParamDef* [],
                                PF_LayerDef*, void*);

enum class Depth { k8 = 8, k16 = 16, k32 = 32 };

// Straight RGBA float, tightly packed rows.
struct Image {
    int w = 0, h = 0;
    std::vector<float> px;

    Image() = default;
    Image(int w_, int h_) : w(w_), h(h_), px((size_t)w_ * h_ * 4, 0.f) {}
    float* at(int x, int y) { return &px[((size_t)y * w + x) * 4]; }
    const float* at(int x, int y) const { return &px[((size_t)y * w + x) * 4]; }
};

struct RenderSpec {
    const Image* a = nullptr;       // input layer (render resolution)
    const Image* b = nullptr;       // layer-param source; nullptr = disconnected
    const Image* aux[2] = {nullptr, nullptr};  // 2nd / 3rd layer params (aux layers)
    PF_LRect request{0, 0, 0, 0};   // output request, layer coords (render px)
    Depth depth = Depth::k32;
    bool gpu = false;
    int ds_den = 1;                 // downsample 1/ds_den on both axes
    int frame = 0;
    bool pre_render_only = false;   // stop after SMART_PRE_RENDER (its host-side checks still run)
};

// ---- the host surface of effects with an Analyze button (aegl/analysis.h) ----
// The layer as a clip of `frames` frames (layer time f * time_step): frame(f) is the picture at render
// resolution, or null where the layer has no pixels there. UI-thread checkouts of the input at other times
// read it (a Render() without a clip uses the deterministic shifted / dimmed copy of RenderSpec::a above).
struct Clip {
    int frames = 0;
    std::function<const Image*(int)> frame;
};
// One UI-thread selector's outcome (USER_CHANGED_PARAM / UPDATE_PARAMS_UI).
struct UiResult {
    PF_Err err = PF_Err_NONE;
    A_long out_flags = 0;
    std::string msg;             // out_data->return_msg
    bool message = false;        // PF_OutFlag_DISPLAY_ERROR_MESSAGE: a message box
    int param_checkouts = 0;     // PF_CHECKOUT_PARAM calls of the input layer during the selector
    int checkouts_open = 0;      // ... still checked out when it returned (must be 0)
};

struct RenderResult {
    PF_Err err = PF_Err_NONE;
    PF_LRect result_rect{0, 0, 0, 0};
    PF_LRect max_result_rect{0, 0, 0, 0};
    bool gpu_possible = false;
    bool guid_mixed = false;
    std::vector<uint8_t> guid;       // every byte the effect mixed into the cache key (GuidMixInPtr)
    int frame_checkouts = 0;         // input checkouts at other times than the current one (TimeOps)
    Image img;                       // covers result_rect exactly
    std::string msg;
};

class MockHost {
public:
    explicit MockHost(EffectMainFn fx);
    ~MockHost();
    MockHost(const MockHost&) = delete;
    MockHost& operator=(const MockHost&) = delete;

    PF_Err GlobalSetup();
    PF_Err ParamsSetup();
    PF_Err About(std::string* text);
    // Brings up the OpenCL device and runs GPU_DEVICE_SETUP. Returns false
    // (with *why) when no device exists or the effect declines the framework.
    bool GpuSetup(std::string* why);
    void GpuSetdown();

    A_long out_flags() const { return out_flags_; }
    A_long out_flags2() const { return out_flags2_; }
    A_long gpu_setup_flags2() const { return gpu_setup_flags2_; }

    // AE param indices: 0 = input layer, 1..NumParams()-1 = effect params.
    int NumParams() const { return (int)params_.size() + 1; }
    const PF_ParamDef& Param(int idx) const { return params_[(size_t)idx - 1]; }
    PF_ParamDef& MutableParam(int idx) { return params_[(size_t)idx - 1]; }
    void ResetParams();  // back to the defaults (also drops any arbitrary-data values set)

    // --- arbitrary-data params (PF_Param_ARBITRARY_DATA, idx = AE param index):
    // the host side of PF_Cmd_ARBITRARY_CALLBACK. Every call goes through the
    // effect's real EffectMain; handles live in the host's handle table.
    PF_Err ArbNew(int idx, PF_ArbitraryH* out);
    PF_Err ArbDispose(int idx, PF_ArbitraryH h);
    PF_Err ArbCopy(int idx, PF_ArbitraryH src, PF_ArbitraryH* dst);
    PF_Err ArbFlatten(int idx, PF_ArbitraryH h, std::vector<uint8_t>* out);   // FLAT_SIZE, then FLATTEN
    PF_Err ArbUnflatten(int idx, const void* data, size_t size, PF_ArbitraryH* out);
    PF_Err ArbInterp(int idx, PF_ArbitraryH left, PF_ArbitraryH right, double t, PF_ArbitraryH* out);
    PF_Err ArbCompare(int idx, PF_ArbitraryH a, PF_ArbitraryH b, PF_ArbCompareResult* out);
    PF_Err ArbPrint(int idx, PF_ArbitraryH h, bool abbreviated, std::string* out);   // PRINT_SIZE, then PRINT
    PF_Err ArbScan(int idx, const std::string& text, PF_ArbitraryH* out);
    // The param's current value, owned by the host from now on (the previous
    // one is disposed through the effect). Checkout hands it out; the default
    // set (PF_ADD_PARAM's dephault) is used until one is set.
    void SetArbitrary(int idx, PF_ArbitraryH h);
    PF_ArbitraryH ArbDefault(int idx) const { return Param(idx).u.arb_d.dephault; }
    // The project's current value (what a render checks out): the one a test or a UI selector set, else the default.
    PF_ArbitraryH ArbValue(int idx) const {
        auto it = arb_values_.find(idx);
        return it != arb_values_.end() ? it->second : ArbDefault(idx);
    }
    bool ui_registered() const { return ui_registered_; }  // the effect called register_ui in PARAMS_SETUP
    // Handle table (the host's host_new_handle & co).
    size_t HandleSize(PF_Handle h) const;
    int HandlesOutstanding() const { return (int)handles_.size(); }
    // Points are stored in FULL-RES layer pixels (converted to render px at
    // checkout, as AE does); unset points use their percentage defaults.
    void SetPoint(int idx, double x_full, double y_full);
    int LayerParamIndex() const;  // 0 when the effect has no layer param
    int AuxLayerParamIndex(int k) const;  // k-th layer param after the first, or 0

    // --- PF_Cmd_UPDATE_PARAMS_UI / PF_Cmd_USER_CHANGED_PARAM (the manifest's enabled_when rules): the effect is handed
    // the current values and answers with PF_UpdateParamUI calls, which are recorded.
    PF_Err UpdateParamsUi();
    PF_Err UserChangedParam(int idx);
    void ClearUiUpdates() { ui_updates_ = 0; ui_flags_.clear(); ui_names_.clear(); }
    int UiUpdates() const { return ui_updates_; }                       // PF_UpdateParamUI calls since the last clear
    bool UiTouched(int idx) const { return ui_flags_.count(idx) != 0; }
    std::string UiName(int idx) const {                                 // the name set by the last update of param idx ("" = none)
        auto it = ui_names_.find(idx);
        return it == ui_names_.end() ? std::string() : it->second;
    }
    bool UiDisabled(int idx) const {                                    // PF_PUI_DISABLED in the last update of param idx
        auto it = ui_flags_.find(idx);
        return it != ui_flags_.end() && (it->second & PF_PUI_DISABLED) != 0;
    }

    RenderResult Render(const RenderSpec& spec);

    // --- effects with an Analyze button (UI-thread selectors) ---
    // The model of the parameter store, as strict as the SDK allows it to be: the project holds the values every render
    // reads (params_ / the arbitrary-data values); a UI selector is handed a WORKING COPY (arbitrary data copied through
    // the effect's own COPY callback) and the project adopts exactly the params the effect flagged
    // PF_ChangeFlag_CHANGED_VALUE (again through COPY), discarding the rest; host_resize_handle returns a NEW handle (the
    // old one disposed), so an effect that does not write a resized handle back is caught. The input layer checked out in
    // such a selector is the clip's frame at that time in the project depth (SetUiDepth); in UPDATE_PARAMS_UI it is black.
    void SetLayerSize(int w, int h) { layer_w_ = w; layer_h_ = h; }  // full-resolution size (in_data->width / height in UI selectors)
    void SetClip(Clip c) { clip_ = std::move(c); }
    // The layer's length in frames as in_data->total_time hands it to the effect: a clip's, else kDefaultLayerFrames.
    static constexpr int kDefaultLayerFrames = 1000;
    int LayerFrames() const { return clip_.frames > 0 ? clip_.frames : kDefaultLayerFrames; }
    // The layer's trimmed span as the AEGP layer suite reports it (AEGP_GetLayerInPoint / AEGP_GetLayerDuration, layer
    // time, in a time scale other than in_data's on purpose): offered only while layer_span_in >= 0 (frames); otherwise
    // the host has no AEGP suites, like before.
    int layer_span_in = -1;
    int layer_span_dur = 0;
    int layer_span_in_off = 0;  // + this many 1/3000 s on the in point: off the 1/24 s frame grid (a reversed layer's)
    long aegp_acquires = 0;     // AEGP suites handed out (an effect must not ask while it does not need the span)
    void SetUiDepth(Depth d) { ui_depth_ = d; }
    UiResult PressButton(int param_index, int frame, int ds_den = 1);
    UiResult UpdateParamsUi(int frame, int ds_den = 1);
    std::string ParamName(int idx) const { return Param(idx).PF_DEF_NAME; }
    A_long ParamUiFlags(int idx) const { return Param(idx).ui_flags; }
    // Progress callbacks while a UI selector runs: return true to cancel (the host's progress bar / abort).
    std::function<bool(int done, int total)> on_progress;
    int progress_calls = 0;
    int param_updates = 0;      // PF_UpdateParamUI calls
    int bad_handle_ops = 0;     // disposes / locks of unknown or already disposed handles
    int fail_checkout_at = -1;  // a UI-thread input checkout at this frame fails (PF_Err_OUT_OF_MEMORY)
    size_t alloc_limit = 0;     // > 0: a handle larger than this fails to allocate / resize
    int resize_calls = 0;
    bool fail_param_ui = false; // PF_UpdateParamUI refuses (an error to the effect)
    // UPDATE_PARAMS_UI hands the effect a NULL arbitrary handle (the SDK documents params[] as the current values but
    // does not promise one in every selector): the effect must read the value by a checkout instead.
    bool update_ui_null_arb = false;

    // --- callback plumbing (public for the C trampolines in mock_host.cpp) ---
    struct WorldInfo {
        PF_PixelFormat format;
        bool gpu;
        void* cl_mem;          // GPU worlds: cl_mem handle
        std::vector<uint8_t> cpu;  // CPU worlds: backing store
        bool owned_by_effect;  // created through CreateGPUWorld
    };
    struct Checkout {
        int layer_index;       // 0 input, else param index
        const Image* img;
        PF_LRect rect;         // result rect (render px)
    };

    PF_Err CbCheckoutParam(PF_ParamIndex index, A_long what_time, PF_ParamDef* def);
    PF_Err CbCheckinParam(PF_ParamDef* def);
    PF_Err CbProgress(A_long current, A_long total);
    PF_Err CbAbort();
    PF_Err CbUpdateParamUI(PF_ParamIndex index, const PF_ParamDef* def);
    PF_Err CbResizeHandle(A_u_longlong new_size, PF_Handle* h);
    PF_Err CbAddParam(PF_ParamIndex index, PF_ParamDefPtr def);
    PF_Err CbRegisterUi(PF_CustomUIInfo* info);
    PF_Handle CbNewHandle(size_t size);
    void* CbLockHandle(PF_Handle h);
    void CbDisposeHandle(PF_Handle h);
    size_t CbHandleSize(PF_Handle h);
    PF_Err CbCheckoutLayer(PF_ParamIndex index, A_long id, const PF_RenderRequest* req,
                           A_long what_time, PF_CheckoutResult* out);
    PF_Err CbGuidMixIn(A_u_long size, const void* buf);
    PF_Err CbCheckoutLayerPixels(A_long id, PF_EffectWorld** pixels);
    PF_Err CbCheckinLayerPixels(A_long id);
    PF_Err CbCheckoutOutput(PF_EffectWorld** out);
    PF_Err CbGetPixelFormat(const PF_EffectWorld* w, PF_PixelFormat* fmt);
    PF_Err CbGpuDeviceInfo(A_u_long device_index, PF_GPUDeviceInfo* info);
    PF_Err CbCreateGpuWorld(A_long w, A_long h, PF_PixelFormat fmt, PF_Boolean clear,
                            PF_EffectWorld** out);
    PF_Err CbDisposeGpuWorld(PF_EffectWorld* w);
    PF_Err CbGetGpuWorldData(PF_EffectWorld* w, void** mem);
    PF_Err CbGetGpuWorldSize(PF_EffectWorld* w, size_t* bytes);
    const void* AcquireSuite(const char* name, int32_t version);

    int suites_outstanding = 0;   // acquire/release balance (leak check)
    int gpu_worlds_outstanding = 0;

private:
    PF_EffectWorld* NewWorld(int w, int h, Depth depth, bool gpu, int pad_px);
    void FreeWorld(PF_EffectWorld* w);
    void Upload(PF_EffectWorld* w, const Image& src, PF_LRect src_rect);
    Image Download(PF_EffectWorld* w);
    void FillSentinel(PF_EffectWorld* w);
    void PrepInData(const RenderSpec* spec);
    void PrepUiInData(int frame, int ds_den);
    UiResult RunUi(PF_Cmd cmd, void* extra, bool update_ui, int frame, int ds_den);

    EffectMainFn fx_;
    PF_InData in_data_;
    PF_OutData out_data_;
    struct _PF_UtilCallbacks* utils_;
    struct SPBasicSuite* basic_;

    PF_Err ArbCall(int idx, PF_ArbParamsExtra& extra);
    PF_Err UiCommand(PF_Cmd cmd, int changed_idx);

    std::vector<PF_ParamDef> params_, defaults_;
    std::map<int, std::pair<double, double>> points_full_res_;
    std::map<int, PF_ArbitraryH> arb_values_;   // arbitrary-data params' current values (host-owned)
    std::map<PF_Handle, size_t> handles_;       // live handles -> size
    bool ui_registered_ = false;
    int ui_updates_ = 0;
    std::map<int, PF_ParamUIFlags> ui_flags_;       // param index -> ui_flags of its last PF_UpdateParamUI
    std::map<int, std::string> ui_names_;           // param index -> the name of its last PF_UpdateParamUI
    A_long out_flags_ = 0, out_flags2_ = 0, gpu_setup_flags2_ = 0;

    // Per-render state.
    const RenderSpec* spec_ = nullptr;
    std::map<A_long, Checkout> checkouts_;
    std::map<A_long, Image> frame_imgs_;  // input checked out at other times (TimeShifted)
    std::map<PF_EffectWorld*, WorldInfo> worlds_;
    std::map<A_long, PF_EffectWorld*> layer_worlds_;
    PF_EffectWorld* output_world_ = nullptr;
    PF_LRect output_rect_{0, 0, 0, 0};
    bool guid_mixed_ = false;
    std::vector<uint8_t> guid_bytes_;
    int frame_checkouts_ = 0;

    // UI-thread selectors.
    Clip clip_;
    Depth ui_depth_ = Depth::k32;
    int layer_w_ = 0, layer_h_ = 0;
    bool in_ui_ = false;                     // inside a UI-thread selector
    bool in_update_ui_ = false;              // inside UPDATE_PARAMS_UI (layer checkouts are black)
    int ui_checkouts_ = 0;
    std::map<const void*, PF_EffectWorld*> param_worlds_;  // PF_CHECKOUT_PARAM worlds by data pointer
    std::vector<PF_ParamDef> ui_params_;     // the working copy handed to the UI selectors (index 0 = the input layer)

    // OpenCL device (opaque here; see mock_host.cpp).
    struct Cl;
    Cl* cl_ = nullptr;
    void* gpu_data_ = nullptr;  // effect-owned, from GPU_DEVICE_SETUP
};

}  // namespace mrdhost
