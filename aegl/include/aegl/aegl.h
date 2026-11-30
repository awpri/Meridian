// mrd_aegl: the only layer that talks to After Effects (INF-07).
// One SmartFX lifecycle implementation shared by every Meridian effect.
// Effects supply an EffectHooks (pad + renderers); generated code supplies the
// EffectDesc (names/flags/params) and the exported entry points.
#pragma once

#include <cstddef>

#include "AEConfig.h"
#include "SPBasic.h"
#include "entry.h"
#include "AE_Effect.h"
#include "AE_EffectUI.h"
#include "AE_EffectCB.h"
#include "AE_EffectCBSuites.h"
#include "AE_EffectGPUSuites.h"
#include "AE_Macros.h"

#ifdef AE_OS_WIN
    #include <Windows.h>
#endif

#include "aegl/ui_rules.h"
#include "mrd/gradstops.h"

namespace aegl {

// TimeOp effects may check the input out at up to this many other times.
inline constexpr int kMaxTimeFrames = 16;
// Auxiliary layer params: layer params after the first (mattes, depth maps).
// Checked out like the first (same request, same time) under ids
// kAuxCheckoutId + i, but never unioned into the result rect.
inline constexpr int kMaxAuxLayers = 2;
inline constexpr int kAuxCheckoutId = 40;
// TimeOp effects may also want layer params at the frame offsets (a moving
// matte): layer slot j (0 = the first layer param, 1 + i = aux layer i),
// frame k under id kTimeLayerCheckoutId + j x kMaxTimeFrames + k. Opted into
// per effect (EffectDesc::time_layers, a bitmask of slots; manifest key
// `time_layers = ["param_id", ...]`).
inline constexpr int kTimeLayerSlots = 1 + kMaxAuxLayers;
inline constexpr int kTimeLayerCheckoutId = 64;
// What an analysis hook may hand from PreRender to Render (Recipe::an / an_bytes).
inline constexpr int kAnalysisFloats = 8;
inline constexpr int kAnalysisBytes = 16;

// ---------------------------------------------------------------- parameters

// GradientStops is an arbitrary-data param (INF-10): a keyframable set of up to
// 16 colour stops (mrd/gradstops.h) edited by the custom Effect Controls UI
// (aegl/src/stops_ui.cpp). The render receives it decoded in Recipe::stops.
enum class ParamType : int { FloatSlider, Popup, Checkbox, Angle, Point, Color, Layer, GradientStops, Button, AnalysisData,
                             GroupStart, GroupEnd };
// GroupStart / GroupEnd (PF_Param_GROUP_START / _END): a twirl-down section in the Effect Controls window around the
// params between them; `label` = its name, `dflt` = 1 adds PF_ParamFlag_START_COLLAPSED (AE starts every group
// collapsed anyway unless the effect sets PF_OutFlag2_PARAM_GROUP_START_COLLAPSED_FLAG; none does). They hold no value (the Recipe skips them)
// but take a param index and id like any param, so a group is appended like any other new param.
// Button (PF_Param_BUTTON, AE's native momentary button; no custom drawing): `label` = the row's name,
// `popup_items` = the text on the button, `dflt` = 0 an action button (PF_ParamFlag_SUPERVISE: a press
// is a PF_Cmd_USER_CHANGED_PARAM, routed to EffectDesc::analysis->user_changed) or 1 a status line
// (disabled; its row name is rewritten by analysis->status at PF_Cmd_UPDATE_PARAMS_UI).
// A button holds no value: the Recipe never reads it.
// AnalysisData (arbitrary data, hidden): the effect's analysis result as ONE flat byte blob (see "analysis" below).

struct ParamSpec {
    ParamType type;
    const char* label;
    double dflt;             // FloatSlider/Angle value; Point x%; Color red 0..255
    double valid_min, valid_max, slider_min, slider_max;  // FloatSlider only
    short precision;                                      // FloatSlider only
    const char* popup_items;                              // "A|B|C" (Popup only)
    int popup_count;
    double dflt2;            // Point y%; Color green 0..255
    double dflt3;            // Color blue 0..255
    // GradientStops only: the default set as n x {pos, r, g, b, a} (0..1) and the
    // height in px of its control in the Effect Controls window.
    const float* stops_default = nullptr;
    int stops_count = 0;
    short ui_height = 0;
    // Popup / Checkbox only: the param controls an `enabled_when` rule of another param (aegl/ui_rules.h), so it is
    // added PF_ParamFlag_SUPERVISE and a change of it refreshes the Effect Controls' enabled state.
    bool supervise = false;
};

// Gradient-stops params per effect (Recipe::stops[k] = the k-th such param, in
// manifest order).
inline constexpr int kMaxStopParams = 2;

// Per-frame parameter snapshot, built in PreRender, consumed in Render.
// Lives in pre_render_data (heap POD) — never in globals, never in sequence_data.
struct Recipe {
    static constexpr int kMaxParams = 64;
    double v[kMaxParams];   // indexed by AE param index (1..n); [0] = input layer, unused
    double v2[kMaxParams];  // second component: Point params' y (x lives in v)
    float col[kMaxParams][3];  // Color params, 0..1 r/g/b (8-bit host values / 255)
    mrd::GradStops stops[kMaxStopParams];  // GradientStops params, decoded + normalized (n >= 1)
    float dsx, dsy;         // downsample factors (render px = source px * ds; <= 1)
    PF_LRect in_rect;       // input rect actually checked out (layer space)
    PF_LRect out_rect;      // result rect we declared (layer space)
    A_long ref_width;       // input layer's original dims (seeded from in_data at
                            // PreRender so the pad hook can use them, then set
                            // from PF_CheckoutResult) —
    A_long ref_height;      // full-res units, WITHOUT downsample (multiply by dsx/dsy
                            // for render space). Frame-relative effects (vignette,
                            // gradients) need these; ROI rects are not the frame.
    A_long frame;           // current_time / time_step (0 when time_step is 0) —
                            // the per-frame seed for time-varying effects (grain)
    PF_LRect in2_rect;      // second input's checked-out rect (two_input effects)
    A_long has_input2;      // nonzero when the layer param is connected and
                            // returned a non-empty rect
    double time_sec;        // current_time / time_scale (seconds) — for
                            // self-animating params (e.g. Phase Speed); any
                            // effect reading it must key the cache via its
                            // time_varying hook (GuidMixIn)
    A_long time_step;       // in_data->time_step: one frame, in time_scale units
    A_long total_frames;    // in_data->total_time / time_step: the layer's
                            // duration in frames (0 when unknown)
    // TimeOp effects (archetype "time", EffectDesc::time): the input frames
    // checked out besides the current one — their offsets from the current
    // frame (in frames) and checked-out rects (layer space).
    int n_frames;
    int frame_offset[kMaxTimeFrames];
    PF_LRect frame_rect[kMaxTimeFrames];
    // Auxiliary layer params (the 2nd / 3rd layer param): checked-out rects
    // (layer space) and whether each is connected with a non-empty rect.
    PF_LRect aux_rect[kMaxAuxLayers];
    A_long has_aux[kMaxAuxLayers];
    // TimeOp layer slots at the frame offsets (EffectDesc::time_layers):
    // checked-out rects (layer space; empty = nothing there).
    PF_LRect frame_layer_rect[kTimeLayerSlots][kMaxTimeFrames];
    // time_step's units per second (in_data->time_scale); with time_step it identifies the time base.
    A_u_long time_scale;
    // Analysis (EffectDesc::analysis; zero for every other effect). Filled in PreRender by the hook's `prepare`
    // from the checked-out value of the effect's AnalysisData param (the same bytes the Effect Controls show);
    // `an_state`, `an[]` and `an_bytes[]` are the effect's own; `an_guid` is a digest of the analysis the frame
    // depends on (0 = none), mixed into the render cache key via GuidMixInPtr.
    A_long an_state;
    unsigned long long an_guid;
    float an[kAnalysisFloats];
    unsigned char an_bytes[kAnalysisBytes];
    // The layer's trimmed span (EffectDesc::span_param on; zero otherwise): its in point and duration in
    // layer time — the time base of in_data->current_time — read in PreRender through the AEGP layer suite.
    // span_known = 0 when the host offers no such suite: users of it then fall back to the whole layer (total_frames).
    A_long span_known;
    double span_in_sec, span_dur_sec;
};

// Input frames at other times, handed to TimeOp renders (world k is null when
// that frame has no pixels there; effects treat it as transparent).
struct FrameSet {
    int n = 0;
    PF_EffectWorld* world[kMaxTimeFrames] = {};
    int origin_x[kMaxTimeFrames] = {};  // dst(0,0) corresponds to world k (origin_x, origin_y)
    int origin_y[kMaxTimeFrames] = {};
    int offset[kMaxTimeFrames] = {};    // frame offset of world k (frames)
    // Layer slot j at frame k's time (EffectDesc::time_layers); null when not
    // requested (bit j of layer_mask clear), disconnected or empty then.
    int layer_mask = 0;
    PF_EffectWorld* layer[kTimeLayerSlots][kMaxTimeFrames] = {};
    int layer_origin_x[kTimeLayerSlots][kMaxTimeFrames] = {};  // layer world coord of dst(0,0)
    int layer_origin_y[kTimeLayerSlots][kMaxTimeFrames] = {};
};

// ---------------------------------------------------------------- render ctx

struct CpuCtx {
    PF_InData* in_data;
    PF_EffectWorld* src;
    PF_EffectWorld* dst;
    PF_PixelFormat format;   // PF_PixelFormat_ARGB32 / ARGB64 / ARGB128
    int origin_x, origin_y;  // dst(0,0) corresponds to src(origin_x, origin_y)
    PF_EffectWorld* src2;    // second input (two_input effects); null when absent
    int origin2_x, origin2_y;
    const FrameSet* frames = nullptr;  // TimeOp effects: the input at other times
    PF_EffectWorld* aux[kMaxAuxLayers] = {};  // 2nd / 3rd layer params; null when absent
    int aux_origin_x[kMaxAuxLayers] = {}, aux_origin_y[kMaxAuxLayers] = {};  // aux coord of dst(0,0)
};

// GPU context. Metal-only today; CUDA/DX fields arrive with INF-08.
// Opaque pointers keep ObjC types out of this header.
struct GpuCtx {
    PF_InData* in_data;
    PF_ProgPtr effect_ref;
    PF_EffectWorld* src;
    PF_EffectWorld* dst;
    int origin_x, origin_y;
    PF_GPU_Framework what_gpu;
    A_u_long device_index;
    void* device_pv;         // id<MTLDevice>
    void* queue_pv;          // id<MTLCommandQueue>
    void* fx_gpu_data;       // aegl-internal per-effect/device kernel table
    PF_GPUDeviceSuite1* gpu_suite;
    PF_EffectWorld* src2;    // second input (two_input effects); null when absent
    int origin2_x, origin2_y;
    const FrameSet* frames = nullptr;  // TimeOp effects: the input at other times
    PF_EffectWorld* aux[kMaxAuxLayers] = {};  // 2nd / 3rd layer params; null when absent
    int aux_origin_x[kMaxAuxLayers] = {}, aux_origin_y[kMaxAuxLayers] = {};  // aux coord of dst(0,0)
};

// One compute dispatch. Buffer args (worlds) come first in kernel-declared
// order; `values` is a single POD struct whose field order/types must match the
// kernel's value-argument list exactly (KernelWrapper packs values as one
// struct buffer on Metal).
struct GpuDispatch {
    const char* kernel;
    unsigned grid_w, grid_h;      // threads to cover; kernels bounds-check
    const PF_EffectWorld* worlds[4];
    int n_worlds;
    const void* values;
    size_t values_size;
};

// Implemented in gpu_metal.mm (macOS). On other platforms these return
// PF_Err_UNRECOGNIZED_PARAM_TYPE until the corresponding backend lands.
PF_Err GpuCreateWorld(const GpuCtx& ctx, int w, int h, PF_EffectWorld** out);
PF_Err GpuDisposeWorld(const GpuCtx& ctx, PF_EffectWorld* world);
PF_Err GpuRun(const GpuCtx& ctx, const GpuDispatch* dispatches, int count);
// A world's pixels to / from the host: width x height x 4 floats (BGRA128, tightly packed: the world's row pitch is
// removed / restored). Read waits for every dispatch queued before it, so the host sees their results; Write has
// landed when it returns. For a stage that runs on the host between GPU passes (the neural depth network,
// mrd/depth_gpu.h DepthGpuChainNeural). Valid for worlds made by GpuCreateWorld.
PF_Err GpuReadWorld(const GpuCtx& ctx, const PF_EffectWorld* world, float* out);
PF_Err GpuWriteWorld(const GpuCtx& ctx, PF_EffectWorld* world, const float* in);

// ---------------------------------------------------------------- effect API

// The Metal shim's per-(effect, device) pipeline table holds this many kernels (aegl/src/gpu_metal.mm; the Linux
// rig's OpenCL backend, tests/host/gpu_opencl.cpp, mirrors it). An effect listing more fails its device setup.
inline constexpr int kMaxGpuKernels = 32;

using PadFn       = void (*)(const Recipe&, int* pad_x, int* pad_y);
using RenderCpuFn = PF_Err (*)(const CpuCtx&, const Recipe&);
using RenderGpuFn = PF_Err (*)(const GpuCtx&, const Recipe&);
using ClipFn      = bool (*)(const Recipe&);
using TimeVaryFn  = bool (*)(const Recipe&);
// How far the OUTPUT may extend past the input layer, when that is less than the checkout pad (an effect that checks out
// the whole layer for an analysis, but whose output only grows by its own apron).
using GrowFn      = void (*)(const Recipe&, int* grow_x, int* grow_y);
// TimeOp: fills offsets[0..n) (frames relative to the current one, from the
// params at the current time; never from the request) and returns n <= max.
using FramesFn    = int (*)(const Recipe&, int* offsets, int max);

struct TimeHooks {
    FramesFn frames;
};

struct EffectHooks {
    PadFn pad;                             // null => no apron (point ops)
    RenderCpuFn render_cpu;                // required — the mandatory CPU path
    const char* metal_source;              // null => no Metal path
    const char* const* metal_kernel_names;
    int metal_kernel_count;
    RenderGpuFn render_gpu;                // required when any GPU backend is present
    ClipFn clip_output_to_input;           // optional: return true to clip the result
                                           // rect to the input's bounds for this frame
                                           // (e.g. blur's Hold Frame edge mode)
    TimeVaryFn time_varying;               // optional: return true when the output
                                           // depends on the frame TIME beyond params +
                                           // input pixels (e.g. animated grain) — aegl
                                           // then mixes the time into AE's cache key
                                           // via GuidMixInPtr so frames don't alias
    GrowFn grow = nullptr;                 // optional: the output's growth past the input (default: the pad)
};

struct EffectDesc;

// Arbitrary-data + custom-UI handlers for effects with a GradientStops param
// (aegl/src/arb_stops.cpp, aegl/src/stops_ui.cpp). Reached ONLY through
// EffectDesc::stops, which the generated registration sets for such effects
// (null for every other one) — so the code is linked into those plug-ins alone.
// All handlers are stateless: arbitrary callbacks arrive on render threads too.
struct StopsHooks {
    // PARAMS_SETUP: add one GradientStops param (default handle + custom control).
    PF_Err (*add_param)(PF_InData*, const ParamSpec&, int uid);
    // PARAMS_SETUP, after the last param: register the Effect Controls UI.
    PF_Err (*register_ui)(PF_InData*);
    // A checked-out param's handle -> a normalized stop set (the default for a
    // null / foreign handle). Used by BuildRecipe.
    PF_Err (*read)(PF_InData*, PF_Handle, mrd::GradStops*);
    // PF_Cmd_ARBITRARY_CALLBACK: NEW, DISPOSE, COPY, FLAT_SIZE, FLATTEN,
    // UNFLATTEN, INTERP, COMPARE, PRINT_SIZE, PRINT, SCAN.
    PF_Err (*arbitrary)(const EffectDesc&, PF_InData*, PF_OutData*, PF_ArbParamsExtra*);
    // PF_Cmd_EVENT: DRAW, DO_CLICK, DRAG, ADJUST_CURSOR, KEYDOWN, ... in the
    // Effect Controls window (a stub on the Linux rig, which has no UI).
    PF_Err (*event)(const EffectDesc&, PF_InData*, PF_OutData*, PF_ParamDef* [], PF_EventExtra*);
};
extern const StopsHooks kStopsHooks;

// ---------------------------------------------------------------- analysis
// An effect with an "Analyze" button keeps its result in ONE hidden arbitrary-data param (manifest
// `type = "analysis_data"`) as a flat byte blob (no pointers, explicit little-endian: what the project file
// stores is the very bytes). Being a parameter, the host owns storing, copying, undoing, saving and handing it
// to every render: the button writes the new value the way the SDK documents for any parameter changed from
// PF_Cmd_USER_CHANGED_PARAM (edit it in `params[]`, set PF_ChangeFlag_CHANGED_VALUE), and a render reads the
// same value through PF_CHECKOUT_PARAM, so what the Effect Controls show and what renders cannot differ. No
// sequence_data, no global, no fixed-size reservation per instance: the empty analysis is the effect's header alone (Stabilize: 64 bytes).
// aegl owns the arbitrary-data callbacks, the button routing (PF_Cmd_USER_CHANGED_PARAM) and the status line
// (PF_Cmd_UPDATE_PARAMS_UI); the effect supplies these hooks. See aegl/analysis.h for the UI-thread helpers.
struct AnalysisBlob {
    const unsigned char* data = nullptr;
    size_t size = 0;
};
struct AnalysisUi;  // aegl/analysis.h

struct AnalysisHooks {
    // The initial value of the param (and of "Reset"): writes the empty blob, <= cap bytes; returns its size.
    size_t (*make_empty)(unsigned char* out, size_t cap);
    // Are these bytes (read back from a project file: UNFLATTEN) worth keeping? false = replaced by make_empty's
    // blob. A newer plug-in's data should be kept (flattened back unchanged) even though this one cannot use it.
    bool (*keep)(AnalysisBlob blob);
    // PreRender (a render thread; every other param already in rec): fill rec.an_state / an / an_bytes / an_guid
    // from the checked-out value. Pure: no globals, no host calls, nothing kept past the call.
    void (*prepare)(Recipe& rec, AnalysisBlob blob);
    // UI thread: the button ui.param_index was pressed.
    PF_Err (*user_changed)(AnalysisUi& ui);
    // UI thread: the status line's text (<= cap - 1 chars; AE limits a param name to 31) for these params and this value.
    void (*status)(const Recipe& rec, AnalysisBlob blob, char* out, size_t cap);
    // The longest blob the effect ever stores (sanity bound for FLAT_SIZE / UNFLATTEN / COPY).
    size_t max_bytes;
};

struct EffectDesc {
    const char* display_name;
    const char* match_name;
    const char* category;
    const char* support_url;
    const char* about_text;
    A_u_long version;
    A_long out_flags;    // must mirror the PiPL exactly (generated + static_asserted)
    A_long out_flags2;
    const ParamSpec* params;  // [num_params - 1] entries; AE index 0 is the input layer
    int num_params;           // AE convention: includes the input layer
    EffectHooks hooks;
    const TimeHooks* time;    // TimeOp effects (archetype "time"); null otherwise
    int time_layers;          // TimeOp effects: bitmask of layer slots (see
                              // kTimeLayerCheckoutId) also checked out per frame
    const StopsHooks* stops;  // effects with a GradientStops param; null otherwise
    const AnalysisHooks* analysis = nullptr;  // effects with an Analyze button + AnalysisData param (manifest `analysis`); else null
    // Manifest `enabled_when` rules (aegl/ui_rules.h): params greyed out in the Effect Controls window while their
    // condition does not hold. Null / 0 for effects without any; the manifest generator then also sets
    // PF_OutFlag_SEND_UPDATE_PARAMS_UI, which GLOBAL_SETUP checks.
    const UiRule* ui_rules = nullptr;
    int num_ui_rules = 0;
    // Effects with an Estimated (AI) depth source (manifest `depth_ai_item = N` on the Depth Source / Method popup):
    // the AE index of that popup, the 1-based item that needs the depth AI model, and the probe of the model's state
    // (aegl::DepthAiStateInt, aegl/depth_coreml.h: a file check, never a load). While that item is chosen and the model
    // is not usable, PF_Cmd_UPDATE_PARAMS_UI renames the popup to say so. Null / 0 for every other effect, which then
    // does not reference the Core ML code at all.
    int ai_param = 0;
    int ai_item = 0;
    int (*ai_state)() = nullptr;
    // PreRender: load if needed, then the state (aegl::DepthAiEnsureInt). With the AI item chosen, whether the network
    // really ran is mixed into the cache key (a frame that fell back to Classic must not be served once the model works).
    int (*ai_ensure)() = nullptr;
    // AE index of a checkbox (the wipes' Auto Transition, manifest `wipe_edge`) that, while on, makes PreRender read
    // the layer's trimmed span (Recipe::span_*) and mix it into the cache key: the transition then runs from the
    // layer's in point to its last frame. 0 = never (no AEGP call is made while it is off).
    int span_param = 0;
};

PF_Err DispatchMain(const EffectDesc& desc, PF_Cmd cmd, PF_InData* in_data,
                    PF_OutData* out_data, PF_ParamDef* params[],
                    PF_LayerDef* output, void* extra);

// ---------------------------------------------------------------- rect utils

inline bool IsEmptyRect(const PF_LRect& r) { return r.right <= r.left || r.bottom <= r.top; }

inline PF_LRect ExpandRect(const PF_LRect& r, int px, int py) {
    if (IsEmptyRect(r)) return PF_LRect{0, 0, 0, 0};
    return PF_LRect{r.left - px, r.top - py, r.right + px, r.bottom + py};
}

inline PF_LRect UnionRect(const PF_LRect& a, const PF_LRect& b) {
    if (IsEmptyRect(a)) return b;
    if (IsEmptyRect(b)) return a;
    PF_LRect r;
    r.left = a.left < b.left ? a.left : b.left;
    r.top = a.top < b.top ? a.top : b.top;
    r.right = a.right > b.right ? a.right : b.right;
    r.bottom = a.bottom > b.bottom ? a.bottom : b.bottom;
    return r;
}

inline PF_LRect IntersectRect(const PF_LRect& a, const PF_LRect& b) {
    PF_LRect r;
    r.left = a.left > b.left ? a.left : b.left;
    r.top = a.top > b.top ? a.top : b.top;
    r.right = a.right < b.right ? a.right : b.right;
    r.bottom = a.bottom < b.bottom ? a.bottom : b.bottom;
    if (IsEmptyRect(r)) return PF_LRect{0, 0, 0, 0};
    return r;
}

}  // namespace aegl
