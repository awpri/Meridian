// aegl: analysis support — the AnalysisData arbitrary-data param's callbacks, the render-side read (PreRender), the
// Analyze / Reset buttons (PF_Cmd_USER_CHANGED_PARAM) and the status line (PF_Cmd_UPDATE_PARAMS_UI).
// See aegl/aegl.h (AnalysisHooks) and aegl/analysis.h for the design and what it relies on in the SDK.
//
// The value is one flat byte blob owned by the host as a parameter value. Every callback is stateless and thread-safe
// (AE calls arbitrary callbacks from render threads too) and never trusts a handle: a null handle, a size of 0 or one
// past the effect's max_bytes reads as the empty blob.
#include "aegl/analysis.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "AE_EffectSuites.h"
#include "Param_Utils.h"
#include "aegl_internal.h"

namespace aegl {
namespace {

constexpr size_t kMaxEmptyBlob = 256;

// Acquires an optional suite without any error message (a missing suite is a quiet fallback).
template <class T>
T* Acquire(PF_InData* in_data, const char* name, int version) {
    if (!in_data->pica_basicP) return nullptr;
    const void* p = nullptr;
    const SPErr e = in_data->pica_basicP->AcquireSuite(name, version, &p);
    return (e == kSPNoError) ? static_cast<T*>(const_cast<void*>(p)) : nullptr;
}
void Release(PF_InData* in_data, const char* name, int version) {
    if (in_data->pica_basicP) in_data->pica_basicP->ReleaseSuite(name, version);
}

// AE index of the effect's AnalysisData param / status line (0 = none).
int DataParamIndex(const EffectDesc& desc) {
    for (int i = 1; i < desc.num_params; ++i)
        if (desc.params[i - 1].type == ParamType::AnalysisData) return i;
    return 0;
}
int StatusParamIndex(const EffectDesc& desc) {
    for (int i = 1; i < desc.num_params; ++i)
        if (desc.params[i - 1].type == ParamType::Button && desc.params[i - 1].dflt != 0.0) return i;
    return 0;
}

// A handle's bytes, locked for the life of the object. size 0 / data null: null handle, empty, or larger than max.
class Locked {
public:
    Locked(PF_InData* in_data, PF_Handle h, size_t max_bytes) : in_(in_data), h_(h) {
        if (!h_) return;
        const size_t n = (size_t)(*in_->utils->host_get_handle_size)(h_);
        if (n == 0 || n > max_bytes) return;
        data_ = static_cast<const unsigned char*>((*in_->utils->host_lock_handle)(h_));
        if (data_) size_ = n;
    }
    ~Locked() {
        if (data_) (*in_->utils->host_unlock_handle)(h_);
    }
    Locked(const Locked&) = delete;
    Locked& operator=(const Locked&) = delete;
    const unsigned char* data() const { return data_; }
    size_t size() const { return size_; }

private:
    PF_InData* in_;
    PF_Handle h_;
    const unsigned char* data_ = nullptr;
    size_t size_ = 0;
};

// A new handle of n bytes (>= 1) holding `bytes`.
PF_Handle NewHandleWith(PF_InData* in_data, const unsigned char* bytes, size_t n) {
    PF_Handle h = (*in_data->utils->host_new_handle)((A_u_longlong)(n ? n : 1));
    if (!h) return nullptr;
    void* p = (*in_data->utils->host_lock_handle)(h);
    if (!p) {
        (*in_data->utils->host_dispose_handle)(h);
        return nullptr;
    }
    if (n) std::memcpy(p, bytes, n);
    (*in_data->utils->host_unlock_handle)(h);
    return h;
}

size_t EmptyBlob(const EffectDesc& desc, unsigned char* tmp) {
    const size_t n = desc.analysis->make_empty(tmp, kMaxEmptyBlob);
    return (n == 0 || n > kMaxEmptyBlob) ? 0 : n;
}

PF_Handle NewEmptyHandle(const EffectDesc& desc, PF_InData* in_data) {
    unsigned char tmp[kMaxEmptyBlob];
    const size_t n = EmptyBlob(desc, tmp);
    return n ? NewHandleWith(in_data, tmp, n) : nullptr;
}

// A handle's bytes as the value they stand for, read where they are (locked for the life of the object): the blob, or the
// empty blob when the handle is unusable (null, empty, larger than the effect's max_bytes, unlockable).
class Value {
public:
    Value(const EffectDesc& desc, PF_InData* in_data, PF_Handle h) : lock_(in_data, h, desc.analysis->max_bytes) {
        if (lock_.data()) {
            data_ = lock_.data();
            size_ = lock_.size();
        } else {
            size_ = EmptyBlob(desc, empty_);
            data_ = empty_;
        }
    }
    Value(const Value&) = delete;
    Value& operator=(const Value&) = delete;
    const unsigned char* data() const { return data_; }
    size_t size() const { return size_; }

private:
    Locked lock_;
    unsigned char empty_[kMaxEmptyBlob];
    const unsigned char* data_ = nullptr;
    size_t size_ = 0;
};

// Calls PF_UpdateParamUI with a status name (cosmetic: a missing suite or a refusal is not an error to anyone).
void SetStatusName(const EffectDesc& desc, PF_InData* in_data, PF_ParamDef* params[], const char* text) {
    const int idx = StatusParamIndex(desc);
    if (idx == 0 || !params || !params[idx]) return;
    if (std::strcmp(params[idx]->PF_DEF_NAME, text) == 0 && (params[idx]->ui_flags & PF_PUI_DISABLED)) return;
    PF_ParamUtilsSuite3* pu = Acquire<PF_ParamUtilsSuite3>(in_data, kPFParamUtilsSuite, kPFParamUtilsSuiteVersion3);
    if (!pu) return;
    PF_ParamDef copy = *params[idx];
    copy.ui_flags |= PF_PUI_DISABLED;
    PF_STRNNCPY(copy.PF_DEF_NAME, text, sizeof copy.PF_DEF_NAME);
    pu->PF_UpdateParamUI(in_data->effect_ref, idx, &copy);
    Release(in_data, kPFParamUtilsSuite, kPFParamUtilsSuiteVersion3);
}

// The status line from the value where it is (locked for the call, never copied: this runs whenever the Effect Controls
// refresh, which is often while scrubbing, and the value may be 393 KB).
void ComputeStatus(const EffectDesc& desc, PF_InData* in_data, PF_ParamDef* params[], const Recipe& rec) {
    if (!desc.analysis || !desc.analysis->status) return;
    const int idx = DataParamIndex(desc);
    char text[PF_MAX_EFFECT_PARAM_NAME_LEN + 1] = {};
    const PF_Handle h = (idx != 0 && params && params[idx]) ? params[idx]->u.arb_d.value : nullptr;
    if (h || idx == 0) {
        const Locked l(in_data, h, desc.analysis->max_bytes);
        desc.analysis->status(rec, AnalysisBlob{l.data(), l.size()}, text, sizeof text);
    } else {
        // The SDK documents params[] as the current values but does not promise an arbitrary handle in every selector:
        // without one the value is checked out the way a render reads it (a non-layer param: allowed here), so the line
        // never claims "No analysis" over an analysis that is there. params[] is tried first because from
        // USER_CHANGED_PARAM it holds the value just stored (a checkout would still return the previous one).
        PF_ParamDef def;
        AEFX_CLR_STRUCT(def);
        if (PF_CHECKOUT_PARAM(in_data, idx, in_data->current_time, in_data->time_step, in_data->time_scale, &def) != PF_Err_NONE)
            return;  // cosmetic: the line stays as it is
        {
            const Locked l(in_data, def.u.arb_d.value, desc.analysis->max_bytes);
            desc.analysis->status(rec, AnalysisBlob{l.data(), l.size()}, text, sizeof text);
        }
        PF_CHECKIN_PARAM(in_data, &def);
    }
    SetStatusName(desc, in_data, params, text);
}

}  // namespace

// ------------------------------------------------------------------ the AnalysisData param

PF_Err AnalysisAddParam(const EffectDesc& desc, PF_InData* in_data, const ParamSpec& s, int uid) {
    PF_ParamDef def;
    AEFX_CLR_STRUCT(def);
    PF_ArbitraryH dflt = NewEmptyHandle(desc, in_data);  // becomes the host's at ADD_PARAM time
    if (!dflt) return PF_Err_OUT_OF_MEMORY;
    // No keyframes (one value for the layer), no Effect Controls row, invisible in the timeline too: the value is
    // written by the Analyze button and read by every render, and is nothing the user edits.
    PF_ADD_ARBITRARY2(s.label, 1, 1, PF_ParamFlag_CANNOT_TIME_VARY, PF_PUI_NO_ECW_UI | PF_PUI_INVISIBLE, dflt, uid, nullptr);
    return PF_Err_NONE;
}

PF_Err AnalysisArbitrary(const EffectDesc& desc, PF_InData* in_data, PF_OutData* out_data, PF_ArbParamsExtra* extra) {
    (void)out_data;
    if (!desc.analysis) return PF_Err_NONE;
    const AnalysisHooks& A = *desc.analysis;
    PF_Err err = PF_Err_NONE;
    switch (extra->which_function) {
        case PF_Arbitrary_NEW_FUNC: {
            PF_Handle h = NewEmptyHandle(desc, in_data);
            *extra->u.new_func_params.arbPH = h;
            if (!h) err = PF_Err_OUT_OF_MEMORY;
            break;
        }
        case PF_Arbitrary_DISPOSE_FUNC:
            if (extra->u.dispose_func_params.arbH) (*in_data->utils->host_dispose_handle)(extra->u.dispose_func_params.arbH);
            break;
        case PF_Arbitrary_COPY_FUNC: {
            // Verbatim: the bytes were checked where they entered (UNFLATTEN / the Analyze that made them).
            const Value v(desc, in_data, extra->u.copy_func_params.src_arbH);
            PF_Handle h = NewHandleWith(in_data, v.data(), v.size());
            *extra->u.copy_func_params.dst_arbPH = h;
            if (!h) err = PF_Err_OUT_OF_MEMORY;
            break;
        }
        case PF_Arbitrary_FLAT_SIZE_FUNC:
            *extra->u.flat_size_func_params.flat_data_sizePLu =
                (A_u_long)Value(desc, in_data, extra->u.flat_size_func_params.arbH).size();
            break;
        case PF_Arbitrary_FLATTEN_FUNC: {
            // The blob is already explicit little-endian, versioned and checksummed (the effect's codec): its bytes ARE the flat form.
            const Value v(desc, in_data, extra->u.flatten_func_params.arbH);
            if (v.size() > extra->u.flatten_func_params.buf_sizeLu) {
                err = PF_Err_INTERNAL_STRUCT_DAMAGED;  // AE gave a buffer smaller than FLAT_SIZE promised
            } else {
                std::memcpy(extra->u.flatten_func_params.flat_dataPV, v.data(), v.size());
            }
            break;
        }
        case PF_Arbitrary_UNFLATTEN_FUNC: {
            // Truncated / corrupt / foreign data yields the empty analysis (the project still opens); the effect's
            // `keep` is deliberately not an error to the host. A newer plug-in's data is kept as it is.
            const unsigned char* p = static_cast<const unsigned char*>(extra->u.unflatten_func_params.flat_dataPV);
            const size_t n = extra->u.unflatten_func_params.buf_sizeLu;
            PF_Handle h = nullptr;
            if (p && n > 0 && n <= A.max_bytes && A.keep && A.keep(AnalysisBlob{p, n})) h = NewHandleWith(in_data, p, n);
            else h = NewEmptyHandle(desc, in_data);
            *extra->u.unflatten_func_params.arbPH = h;
            if (!h) err = PF_Err_OUT_OF_MEMORY;
            break;
        }
        case PF_Arbitrary_INTERP_FUNC: {
            // Never keyframed (PF_ParamFlag_CANNOT_TIME_VARY); if a host asks anyway the value holds until the right key.
            const PF_Handle src = extra->u.interp_func_params.tF < 0.5 ? extra->u.interp_func_params.left_arbH
                                                                       : extra->u.interp_func_params.right_arbH;
            const Value v(desc, in_data, src);
            PF_Handle h = NewHandleWith(in_data, v.data(), v.size());
            *extra->u.interp_func_params.interpPH = h;
            if (!h) err = PF_Err_OUT_OF_MEMORY;
            break;
        }
        case PF_Arbitrary_COMPARE_FUNC: {
            // A total order: by size, then byte by byte (an unusable handle compares as the empty blob).
            const Value a(desc, in_data, extra->u.compare_func_params.a_arbH);
            const Value b(desc, in_data, extra->u.compare_func_params.b_arbH);
            int c = a.size() < b.size() ? -1 : (a.size() > b.size() ? 1 : 0);
            if (c == 0 && a.size() > 0) {
                const int m = std::memcmp(a.data(), b.data(), a.size());
                c = m < 0 ? -1 : (m > 0 ? 1 : 0);
            }
            *extra->u.compare_func_params.compareP = c == 0 ? PF_ArbCompare_EQUAL : (c < 0 ? PF_ArbCompare_LESS : PF_ArbCompare_MORE);
            break;
        }
        case PF_Arbitrary_PRINT_SIZE_FUNC:
            *extra->u.print_size_func_params.print_sizePLu = 48;
            break;
        case PF_Arbitrary_PRINT_FUNC: {
            const size_t n = Value(desc, in_data, extra->u.print_func_params.arbH).size();
            if (extra->u.print_func_params.print_sizeLu > 0) {
                std::snprintf(extra->u.print_func_params.print_bufferPC, extra->u.print_func_params.print_sizeLu,
                              (extra->u.print_func_params.print_flags & PF_ArbPrint_ABBREVIATED) ? "%zu B" : "analysis data, %zu bytes", n);
            }
            break;
        }
        case PF_Arbitrary_SCAN_FUNC: {
            // The value has no text form (it is never keyframed): text reads as the empty analysis, never as an error
            // that could stop a paste.
            PF_Handle h = NewEmptyHandle(desc, in_data);
            *extra->u.scan_func_params.arbPH = h;
            if (!h) err = PF_Err_OUT_OF_MEMORY;
            break;
        }
        default:
            break;  // a selector from a newer AE: not ours to answer
    }
    return err;
}

// ------------------------------------------------------------------ render side

PF_Err AnalysisPrepare(const EffectDesc& desc, PF_InData* in_data, Recipe& rec) {
    if (!desc.analysis || !desc.analysis->prepare) return PF_Err_NONE;
    const int idx = DataParamIndex(desc);
    if (idx == 0) return PF_Err_NONE;
    PF_Err err = PF_Err_NONE, err2 = PF_Err_NONE;
    PF_ParamDef def;
    AEFX_CLR_STRUCT(def);
    ERR(PF_CHECKOUT_PARAM(in_data, idx, in_data->current_time, in_data->time_step, in_data->time_scale, &def));
    if (!err) {
        {
            // The checked-out handle is host-owned: read it where it is, locked, for the duration of the call.
            const Locked l(in_data, def.u.arb_d.value, desc.analysis->max_bytes);
            desc.analysis->prepare(rec, AnalysisBlob{l.data(), l.size()});
        }
        ERR2(PF_CHECKIN_PARAM(in_data, &def));
    }
    return err ? err : err2;
}

// ------------------------------------------------------------------ UI thread

PF_Err AnalysisUserChanged(const EffectDesc& desc, PF_InData* in_data, PF_OutData* out_data, PF_ParamDef* params[],
                           void* extra) {
    if (!desc.analysis || !desc.analysis->user_changed || !extra || !params) return PF_Err_NONE;
    const int idx = (int)static_cast<const PF_UserChangedParamExtra*>(extra)->param_index;
    if (idx < 1 || idx >= desc.num_params || desc.params[idx - 1].type != ParamType::Button) return PF_Err_NONE;
    AnalysisUi ui;
    ui.desc = &desc;
    ui.in_data = in_data;
    ui.out_data = out_data;
    ui.params = params;
    ui.param_index = idx;
    std::memset(&ui.rec, 0, sizeof ui.rec);
    if (FillRecipeFromParams(desc, in_data, params, ui.rec) != PF_Err_NONE) return PF_Err_NONE;
    // The effect reports its own failures to the user (AnalysisMessage): a refused or failed analysis changes nothing and
    // must not become an error that makes After Effects drop the edit or show a second alert.
    desc.analysis->user_changed(ui);
    return PF_Err_NONE;
}

PF_Err AnalysisUpdateUi(const EffectDesc& desc, PF_InData* in_data, PF_OutData*, PF_ParamDef* params[]) {
    // A cosmetic update: whatever goes wrong here is nobody's error.
    if (!desc.analysis || !desc.analysis->status || !params) return PF_Err_NONE;
    Recipe rec;
    std::memset(&rec, 0, sizeof rec);
    if (FillRecipeFromParams(desc, in_data, params, rec) == PF_Err_NONE) ComputeStatus(desc, in_data, params, rec);
    return PF_Err_NONE;
}

PF_Err AnalysisStore(AnalysisUi& ui, const unsigned char* bytes, size_t n) {
    const EffectDesc& desc = *ui.desc;
    PF_InData* in_data = ui.in_data;
    const int idx = DataParamIndex(desc);
    if (idx == 0 || !bytes || n == 0 || n > desc.analysis->max_bytes || !ui.params || !ui.params[idx]) return PF_Err_BAD_CALLBACK_PARAM;
    PF_ParamDef* p = ui.params[idx];
    // `bytes` may point into the current value, which the resize can move: keep a private copy first.
    const std::vector<unsigned char> mine(bytes, bytes + n);
    PF_Handle h = p->u.arb_d.value;
    if (!h) {
        h = NewHandleWith(in_data, mine.data(), n);
        if (!h) return PF_Err_OUT_OF_MEMORY;
    } else {
        PF_Handle r = h;
        const PF_Err e = (*in_data->utils->host_resize_handle)((A_u_longlong)n, &r);  // "Handle Value May Change"
        if (e || !r) return e ? e : PF_Err_OUT_OF_MEMORY;                                // a failed resize leaves `h` as it was
        h = r;
        void* dst = (*in_data->utils->host_lock_handle)(h);
        if (!dst) {
            p->u.arb_d.value = h;  // the resize succeeded: `h` is the value's handle now, whatever its contents
            return PF_Err_OUT_OF_MEMORY;
        }
        std::memcpy(dst, mine.data(), n);
        (*in_data->utils->host_unlock_handle)(h);
    }
    p->u.arb_d.value = h;
    p->uu.change_flags |= PF_ChangeFlag_CHANGED_VALUE;
    return PF_Err_NONE;
}

void AnalysisRefreshStatus(AnalysisUi& ui) {
    ComputeStatus(*ui.desc, ui.in_data, ui.params, ui.rec);
}

bool AnalysisProgress(AnalysisUi& ui, int done, int total) {
    PF_InData* in_data = ui.in_data;
    if (in_data->inter.progress) return PF_PROGRESS(in_data, done, total) != 0;
    return in_data->inter.abort ? PF_ABORT(in_data) != 0 : false;  // no progress bar from this host: still abortable
}

void AnalysisSetPopup(AnalysisUi& ui, int param_index, int value) {
    if (param_index < 1 || param_index >= ui.desc->num_params || !ui.params || !ui.params[param_index]) return;
    if (ui.desc->params[param_index - 1].type != ParamType::Popup) return;
    PF_ParamDef* p = ui.params[param_index];
    if (p->u.pd.value == value) return;
    p->u.pd.value = value;
    p->uu.change_flags |= PF_ChangeFlag_CHANGED_VALUE;  // the SDK's own pattern for changing another param (Supervisor)
    ui.rec.v[param_index] = (double)value;
}

void AnalysisMessage(AnalysisUi& ui, const char* text) {
    PF_STRNNCPY(ui.out_data->return_msg, text, sizeof ui.out_data->return_msg);
    ui.out_data->out_flags |= PF_OutFlag_DISPLAY_ERROR_MESSAGE;
}

AnalysisFrame::AnalysisFrame(AnalysisUi& ui, A_long layer_time) : in_data_(ui.in_data) {
    AEFX_CLR_STRUCT(def_);
    err_ = PF_CHECKOUT_PARAM(in_data_, 0 /*the input layer*/, layer_time, in_data_->time_step, in_data_->time_scale, &def_);
    if (err_) return;
    held_ = true;
    if (!def_.u.ld.data) return;  // no pixels at this time
    PF_WorldSuite2* ws = Acquire<PF_WorldSuite2>(in_data_, kPFWorldSuite, kPFWorldSuiteVersion2);
    if (!ws) {
        err_ = PF_Err_BAD_CALLBACK_PARAM;
        return;
    }
    const PF_Err e = ws->PF_GetPixelFormat(&def_.u.ld, &format_);
    Release(in_data_, kPFWorldSuite, kPFWorldSuiteVersion2);
    if (e) {
        err_ = e;
        return;
    }
    world_ = &def_.u.ld;
}

AnalysisFrame::~AnalysisFrame() {
    if (held_) PF_CHECKIN_PARAM(in_data_, &def_);
}

}  // namespace aegl
