// aegl: the arbitrary-data param behind MRD Gradient Stops (INF-10) — the host
// handle layer. The data model, the flat / text codecs and the interpolation
// are host-agnostic and live (and are tested) in mrd_core (mrd/gradstops.h);
// this file only moves them in and out of After Effects' handles.
//
// The handle holds one mrd::GradStops (fixed size, native byte order: it never
// leaves the process — the project file gets the explicit little-endian flat
// form from FLATTEN). Every callback is stateless and thread-safe (AE calls
// them from render threads too: INTERP at checkout) and never trusts a handle:
// wrong size or null reads as the default set.
//
// sequence_data: none. The gradient is a param, so AE owns its storage, undo,
// keyframes and copy / paste; the UI's transient state (selected stop, drag
// preview) lives in the Effect Controls context (PF_Context::plugin_state),
// never in a global and never written by a render.
#include <cstring>

#include "AEFX_SuiteHelper.h"
#include "Param_Utils.h"
#include "aegl_internal.h"

namespace aegl {
namespace {

constexpr short kDefaultUiHeight = 72;   // control height in the Effect Controls window
constexpr short kUiWidth = 240;          // a hint; the control gets the window's width

PF_Handle NewStopsHandle(PF_InData* in_data, const mrd::GradStops& g) {
    PF_Handle h = PF_NEW_HANDLE(sizeof(mrd::GradStops));
    if (!h) return nullptr;
    void* p = PF_LOCK_HANDLE(h);
    if (!p) {
        PF_DISPOSE_HANDLE(h);
        return nullptr;
    }
    std::memcpy(p, &g, sizeof(g));
    PF_UNLOCK_HANDLE(h);
    return h;
}

}  // namespace

// Copies a handle's set out (locked, size-checked, normalized); the default
// for a null or foreign-sized handle. False only when the host cannot lock it.
bool ReadStopsHandle(PF_InData* in_data, PF_Handle h, mrd::GradStops* out) {
    *out = mrd::GradDefault();
    if (!h) return true;
    if ((size_t)PF_GET_HANDLE_SIZE(h) < sizeof(mrd::GradStops)) return true;
    const void* p = PF_LOCK_HANDLE(h);
    if (!p) return false;
    mrd::GradStops g;
    std::memcpy(&g, p, sizeof(g));
    PF_UNLOCK_HANDLE(h);
    mrd::GradNormalize(g);
    *out = g;
    return true;
}

// Overwrites a live param handle in place: the custom UI edits the value the
// host handed the event, and PF_ChangeFlag_CHANGED_VALUE makes it the param's
// new (undoable) value. False when the handle is unusable.
bool WriteStopsHandle(PF_InData* in_data, PF_Handle h, const mrd::GradStops& g) {
    if (!h || (size_t)PF_GET_HANDLE_SIZE(h) < sizeof(mrd::GradStops)) return false;
    void* p = PF_LOCK_HANDLE(h);
    if (!p) return false;
    std::memcpy(p, &g, sizeof(g));
    PF_UNLOCK_HANDLE(h);
    return true;
}

namespace {

// The manifest default of the param an arbitrary callback is for (its id is
// the param's uid, set in AddStopsParam); the black-to-white set if unknown.
mrd::GradStops DefaultFor(const EffectDesc& desc, int id) {
    for (int i = 0; i + 1 < desc.num_params; ++i) {
        const ParamSpec& s = desc.params[i];
        if (s.type == ParamType::GradientStops && i + 1 == id && s.stops_default) {
            return mrd::GradFromList(s.stops_default, s.stops_count);
        }
    }
    return mrd::GradDefault();
}

PF_Err AddStopsParam(PF_InData* in_data, const ParamSpec& s, int uid) {
    PF_ParamDef def;
    AEFX_CLR_STRUCT(def);
    const mrd::GradStops d = s.stops_default ? mrd::GradFromList(s.stops_default, s.stops_count)
                                             : mrd::GradDefault();
    PF_ArbitraryH dflt = NewStopsHandle(in_data, d);  // becomes the host's at ADD_PARAM time
    if (!dflt) return PF_Err_OUT_OF_MEMORY;
    // PF_PUI_CONTROL: the Effect Controls window sends this param's control
    // area DRAW / DO_CLICK / DRAG / ADJUST_CURSOR (needs PF_OutFlag_CUSTOM_UI,
    // which the manifest generator sets for a gradient_stops param). The
    // stopwatch / keyframes stay the host's standard ones.
    PF_ADD_ARBITRARY2(s.label, kUiWidth, s.ui_height > 0 ? s.ui_height : kDefaultUiHeight, PF_ParamFlag_NONE,
                      PF_PUI_CONTROL, dflt, uid, nullptr);
    return PF_Err_NONE;
}

PF_Err RegisterUi(PF_InData* in_data) {
    PF_CustomUIInfo ci;
    AEFX_CLR_STRUCT(ci);
    ci.events = PF_CustomEFlag_EFFECT;  // the Effect Controls window only (no comp / layer UI)
    ci.comp_ui_alignment = PF_UIAlignment_NONE;
    ci.layer_ui_alignment = PF_UIAlignment_NONE;
    ci.preview_ui_alignment = PF_UIAlignment_NONE;
    return (*in_data->inter.register_ui)(in_data->effect_ref, &ci);
}

PF_Err ReadStops(PF_InData* in_data, PF_Handle h, mrd::GradStops* out) {
    return ReadStopsHandle(in_data, h, out) ? PF_Err_NONE : PF_Err_OUT_OF_MEMORY;
}

PF_Err Arbitrary(const EffectDesc& desc, PF_InData* in_data, PF_OutData* out_data, PF_ArbParamsExtra* extra) {
    (void)out_data;
    PF_Err err = PF_Err_NONE;
    mrd::GradStops a, b;
    switch (extra->which_function) {
        case PF_Arbitrary_NEW_FUNC: {
            PF_Handle h = NewStopsHandle(in_data, DefaultFor(desc, extra->id));
            *extra->u.new_func_params.arbPH = h;
            if (!h) err = PF_Err_OUT_OF_MEMORY;
            break;
        }
        case PF_Arbitrary_DISPOSE_FUNC:
            if (extra->u.dispose_func_params.arbH) PF_DISPOSE_HANDLE(extra->u.dispose_func_params.arbH);
            break;
        case PF_Arbitrary_COPY_FUNC: {
            if (!ReadStopsHandle(in_data, extra->u.copy_func_params.src_arbH, &a)) err = PF_Err_OUT_OF_MEMORY;
            if (!err) {
                PF_Handle h = NewStopsHandle(in_data, a);
                *extra->u.copy_func_params.dst_arbPH = h;
                if (!h) err = PF_Err_OUT_OF_MEMORY;
            }
            break;
        }
        case PF_Arbitrary_FLAT_SIZE_FUNC:
            if (!ReadStopsHandle(in_data, extra->u.flat_size_func_params.arbH, &a)) err = PF_Err_OUT_OF_MEMORY;
            *extra->u.flat_size_func_params.flat_data_sizePLu = (A_u_long)mrd::GradFlatSize(a);
            break;
        case PF_Arbitrary_FLATTEN_FUNC:
            // Explicit little-endian, versioned, checksummed bytes (mrd/gradstops.h) — never a struct dump.
            if (!ReadStopsHandle(in_data, extra->u.flatten_func_params.arbH, &a)) err = PF_Err_OUT_OF_MEMORY;
            if (!err &&
                mrd::GradFlatten(a, extra->u.flatten_func_params.flat_dataPV, extra->u.flatten_func_params.buf_sizeLu) == 0) {
                err = PF_Err_INTERNAL_STRUCT_DAMAGED;  // AE gave a buffer smaller than FLAT_SIZE promised
            }
            break;
        case PF_Arbitrary_UNFLATTEN_FUNC: {
            // Truncated / corrupt / foreign data yields the param's own default set (the project
            // still opens); the codec's status is deliberately not an error to the host.
            if (!mrd::GradDecodeUsable(mrd::GradUnflatten(extra->u.unflatten_func_params.flat_dataPV,
                                                          extra->u.unflatten_func_params.buf_sizeLu, &a))) {
                a = DefaultFor(desc, extra->id);
            }
            PF_Handle h = NewStopsHandle(in_data, a);
            *extra->u.unflatten_func_params.arbPH = h;
            if (!h) err = PF_Err_OUT_OF_MEMORY;
            break;
        }
        case PF_Arbitrary_INTERP_FUNC: {
            if (!ReadStopsHandle(in_data, extra->u.interp_func_params.left_arbH, &a) ||
                !ReadStopsHandle(in_data, extra->u.interp_func_params.right_arbH, &b)) {
                err = PF_Err_OUT_OF_MEMORY;
            }
            if (!err) {
                PF_Handle h = NewStopsHandle(in_data, mrd::GradInterp(a, b, extra->u.interp_func_params.tF));
                *extra->u.interp_func_params.interpPH = h;
                if (!h) err = PF_Err_OUT_OF_MEMORY;
            }
            break;
        }
        case PF_Arbitrary_COMPARE_FUNC: {
            if (!ReadStopsHandle(in_data, extra->u.compare_func_params.a_arbH, &a) ||
                !ReadStopsHandle(in_data, extra->u.compare_func_params.b_arbH, &b)) {
                err = PF_Err_OUT_OF_MEMORY;
            }
            const int c = mrd::GradCompare(a, b);
            *extra->u.compare_func_params.compareP =
                c == 0 ? PF_ArbCompare_EQUAL : (c < 0 ? PF_ArbCompare_LESS : PF_ArbCompare_MORE);
            break;
        }
        case PF_Arbitrary_PRINT_SIZE_FUNC:
            *extra->u.print_size_func_params.print_sizePLu = (A_u_long)mrd::kGradPrintMaxBytes;
            break;
        case PF_Arbitrary_PRINT_FUNC:
            if (!ReadStopsHandle(in_data, extra->u.print_func_params.arbH, &a)) err = PF_Err_OUT_OF_MEMORY;
            if (!err) {
                mrd::GradPrint(a, (extra->u.print_func_params.print_flags & PF_ArbPrint_ABBREVIATED) != 0,
                               extra->u.print_func_params.print_bufferPC, extra->u.print_func_params.print_sizeLu);
            }
            break;
        case PF_Arbitrary_SCAN_FUNC:
            if (mrd::GradScan(extra->u.scan_func_params.bufPC, extra->u.scan_func_params.bytes_to_scanLu, &a)) {
                PF_Handle h = NewStopsHandle(in_data, a);
                *extra->u.scan_func_params.arbPH = h;
                if (!h) err = PF_Err_OUT_OF_MEMORY;
            } else {
                err = PF_Err_CANNOT_PARSE_KEYFRAME_TEXT;
            }
            break;
        default:
            break;  // a selector from a newer AE: not ours to answer
    }
    return err;
}

}  // namespace

// Defined here (external linkage, declared in aegl.h). A const table of function
// pointers: constant-initialized, never written (the thread-safety scan allows k* tables).
const StopsHooks kStopsHooks = {AddStopsParam, RegisterUi, ReadStops, Arbitrary, StopsUiEvent};

}  // namespace aegl
