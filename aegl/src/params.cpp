// aegl: manifest param table -> AE params, and per-frame checkout -> Recipe.
#include "aegl_internal.h"

#include "AE_EffectSuites.h"
#include "Param_Utils.h"

#include <cstdio>

namespace aegl {

PF_Err SetupParams(const EffectDesc& desc, PF_InData* in_data, PF_OutData* out_data) {
    PF_Err err = PF_Err_NONE;
    PF_ParamDef def;

    for (int i = 0; i < desc.num_params - 1 && !err; ++i) {
        const ParamSpec& s = desc.params[i];
        const int id = i + 1;  // stable param UID; new params must only ever be appended
        AEFX_CLR_STRUCT(def);
        switch (s.type) {
            case ParamType::FloatSlider:
                PF_ADD_FLOAT_SLIDERX(s.label,
                                     (PF_FpShort)s.valid_min, (PF_FpShort)s.valid_max,
                                     (PF_FpShort)s.slider_min, (PF_FpShort)s.slider_max,
                                     (PF_FpLong)s.dflt, s.precision,
                                     PF_ValueDisplayFlag_NONE, 0, id);
                break;
            case ParamType::Popup:
                PF_ADD_POPUPX(s.label, s.popup_count, (A_short)s.dflt, s.popup_items,
                              s.supervise ? PF_ParamFlag_SUPERVISE : 0, id);
                break;
            case ParamType::Checkbox:
                PF_ADD_CHECKBOXX(s.label, (A_Boolean)(s.dflt != 0), s.supervise ? PF_ParamFlag_SUPERVISE : 0, id);
                break;
            case ParamType::Angle:
                PF_ADD_ANGLE(s.label, s.dflt, id);  // default in degrees (FLOAT2FIX inside)
                break;
            case ParamType::Point:
                // Defaults are percentages of the layer (SDK-documented).
                PF_ADD_POINT(s.label, s.dflt, s.dflt2, 0 /*restrict_bounds*/, id);
                break;
            case ParamType::Color:
                PF_ADD_COLOR(s.label, (A_u_char)s.dflt, (A_u_char)s.dflt2,
                             (A_u_char)s.dflt3, id);
                break;
            case ParamType::Layer:
                PF_ADD_LAYER(s.label, PF_LayerDefault_NONE, id);
                break;
            case ParamType::GradientStops:
                // Arbitrary data (INF-10): the handlers + the custom control live
                // behind desc.stops, which only effects with this param carry.
                if (!desc.stops) return PF_Err_INTERNAL_STRUCT_DAMAGED;
                err = desc.stops->add_param(in_data, s, id);
                break;
            case ParamType::Button: {
                // dflt 1 = a disabled status line, else an action button (a press -> USER_CHANGED_PARAM).
                // AE_Effect.h: "PF_Param_BUTTON must combine with PF_ParamFlag_SUPERVISE" - the status line
                // too (it is disabled, so it is never pressed).
                const bool status = s.dflt != 0.0;
                PF_ADD_BUTTON(s.label, s.popup_items, status ? PF_PUI_DISABLED : PF_PUI_NONE, PF_ParamFlag_SUPERVISE, id);
                break;
            }
            case ParamType::AnalysisData:
                // Arbitrary data (hidden): the effect's analysis result, see aegl/analysis.h.
                if (!desc.analysis) return PF_Err_INTERNAL_STRUCT_DAMAGED;
                err = AnalysisAddParam(desc, in_data, s, id);
                break;
            case ParamType::GroupStart:
                PF_ADD_TOPICX(s.label, s.dflt != 0.0 ? PF_ParamFlag_START_COLLAPSED : 0, id);
                break;
            case ParamType::GroupEnd:
                AEFX_CLR_STRUCT(def);
                PF_END_TOPIC(id);
                break;
        }
    }
    if (!err && desc.stops) err = desc.stops->register_ui(in_data);
    out_data->num_params = desc.num_params;
    return err;
}

// The Effect Controls window's enabled state, from the manifest's `enabled_when` rules (aegl/ui_rules.h). Called for
// PF_Cmd_UPDATE_PARAMS_UI and PF_Cmd_USER_CHANGED_PARAM, where `params` hold the current values. Only ui_flags'
// PF_PUI_DISABLED changes, on a copy of the host's param (the host's is read-only), through PF_UpdateParamUI: cosmetic,
// not undoable, no value touched. Called for every rule target every time (the SDK's Supervisor sample does the same),
// not only on a change: whether the flags a command hands us reflect an earlier update is not documented. A host
// without the suite just keeps everything enabled, and a failing PF_UpdateParamUI is not reported (a greyed-out control
// is not worth an error dialog; the mock-host rig checks that the calls land).
void UpdateParamsUi(const EffectDesc& desc, PF_InData* in_data, PF_ParamDef* params[]) {
    const bool rules = desc.ui_rules && desc.num_ui_rules > 0;
    const bool ai = desc.ai_param > 0 && desc.ai_param < desc.num_params && desc.ai_state;
    if ((!rules && !ai) || !params || !in_data->pica_basicP) return;
    const void* raw = nullptr;
    (*in_data->pica_basicP->AcquireSuite)(kPFParamUtilsSuite, kPFParamUtilsSuiteVersion3, &raw);
    const PF_ParamUtilsSuite3* suite = static_cast<const PF_ParamUtilsSuite3*>(raw);
    if (!suite) return;
    auto value_of = [&](int idx) -> int {
        if (idx <= 0 || idx >= desc.num_params || !params[idx]) return -1;
        switch (desc.params[idx - 1].type) {
            case ParamType::Popup: return (int)params[idx]->u.pd.value;
            case ParamType::Checkbox: return (int)params[idx]->u.bd.value;
            default: return -1;
        }
    };
    for (int i = 0; rules && suite->PF_UpdateParamUI && i < desc.num_ui_rules; ++i) {
        const UiRule& rule = desc.ui_rules[i];
        if (rule.target <= 0 || rule.target >= desc.num_params || !params[rule.target]) continue;
        PF_ParamDef def = *params[rule.target];
        if (UiRuleEnabled(rule, value_of))
            def.ui_flags &= ~PF_PUI_DISABLED;
        else
            def.ui_flags |= PF_PUI_DISABLED;
        (void)suite->PF_UpdateParamUI(in_data->effect_ref, rule.target, &def);
    }
    // The depth AI status: while the Estimated (AI) item is chosen and the model cannot be used (not found, failed to load,
    // not on this platform) the popup's name says so; the render then runs the Classic estimate. The text is cosmetic (a
    // name is at most 31 characters) and follows the state whenever the Effect Controls refresh.
    if (ai && params[desc.ai_param] && suite->PF_UpdateParamUI) {
        PF_ParamDef def = *params[desc.ai_param];
        const char* label = desc.params[desc.ai_param - 1].label;
        const char* why = nullptr;
        if ((int)def.u.pd.value == desc.ai_item) {
            switch (desc.ai_state()) {
                case 0: why = "no AI here"; break;      // kDepthAiUnavailable
                case 1: why = "AI model missing"; break;  // kDepthAiNotFound
                case 4: why = "AI model failed"; break;   // kDepthAiFailed
                default: break;
            }
        }
        if (why)
            std::snprintf(def.PF_DEF_NAME, sizeof(def.PF_DEF_NAME), "%s (%s)", label, why);
        else
            std::snprintf(def.PF_DEF_NAME, sizeof(def.PF_DEF_NAME), "%s", label);
        (void)suite->PF_UpdateParamUI(in_data->effect_ref, desc.ai_param, &def);
    }
    (*in_data->pica_basicP->ReleaseSuite)(kPFParamUtilsSuite, kPFParamUtilsSuiteVersion3);
}

PF_Err BuildRecipe(const EffectDesc& desc, PF_InData* in_data, Recipe& rec) {
    PF_Err err = PF_Err_NONE, err2 = PF_Err_NONE;

    // Recipe::stops[k] stays zeroed (n = 0) unless the effect has the k-th GradientStops
    // param; nothing here may touch mrd_core's gradient code, so effects without one do
    // not link it.
    int stops_slot = 0;
    for (int i = 1; i < desc.num_params && !err; ++i) {
        const ParamSpec& s = desc.params[i - 1];
        if (s.type == ParamType::Layer || s.type == ParamType::Button || s.type == ParamType::AnalysisData ||
            s.type == ParamType::GroupStart || s.type == ParamType::GroupEnd) {
            // layer inputs are checked out in PreRender; a button and a group hold no value; the analysis value is read
            // last (below)
            continue;
        }
        PF_ParamDef def;
        AEFX_CLR_STRUCT(def);
        ERR(PF_CHECKOUT_PARAM(in_data, i, in_data->current_time, in_data->time_step,
                              in_data->time_scale, &def));
        if (!err) {
            switch (s.type) {
                case ParamType::FloatSlider: rec.v[i] = def.u.fs_d.value; break;
                case ParamType::Popup:       rec.v[i] = (double)def.u.pd.value; break;
                case ParamType::Checkbox:    rec.v[i] = (double)def.u.bd.value; break;
                case ParamType::Angle:       rec.v[i] = def.u.ad.value / 65536.0; break;  // Fixed -> degrees
                case ParamType::Point:
                    // Fixed -> layer pixels at render resolution (classic AE
                    // behavior; the header only documents the DEFAULTS' units —
                    // QA checklist pins the crosshair 1:1 at full and half res).
                    rec.v[i] = def.u.td.x_value / 65536.0;
                    rec.v2[i] = def.u.td.y_value / 65536.0;
                    break;
                case ParamType::Color:
                    rec.col[i][0] = def.u.cd.value.red / 255.f;
                    rec.col[i][1] = def.u.cd.value.green / 255.f;
                    rec.col[i][2] = def.u.cd.value.blue / 255.f;
                    break;
                case ParamType::GradientStops:
                    // The checked-out handle is host-owned: copy it out (locked,
                    // size-checked, normalized) so Render never touches the host's data.
                    if (desc.stops && stops_slot < kMaxStopParams) {
                        err = desc.stops->read(in_data, def.u.arb_d.value, &rec.stops[stops_slot]);
                        ++stops_slot;
                    }
                    break;
                case ParamType::Layer:
                case ParamType::Button:
                case ParamType::AnalysisData:
                case ParamType::GroupStart:
                case ParamType::GroupEnd:
                    break;  // unreachable: skipped before checkout above
            }
        }
        ERR2(PF_CHECKIN_PARAM(in_data, &def));
    }
    // The effect's analysis, from the value the host holds for the AnalysisData param: after every other param is in the
    // recipe (the hook reads Motion Source, Search Range, ...), in the same PreRender the render's decisions are made in.
    if (!err && !err2 && desc.analysis) err = AnalysisPrepare(desc, in_data, rec);
    return err ? err : err2;
}

// The same snapshot from a params[] array (PF_Cmd_USER_CHANGED_PARAM / UPDATE_PARAMS_UI hand the
// current values of every non-layer param there; no checkout, so it is also safe where checking
// out is not). Frame / time fields come from in_data; layer rects stay zero.
PF_Err FillRecipeFromParams(const EffectDesc& desc, PF_InData* in_data, PF_ParamDef* params[], Recipe& rec) {
    auto ratio = [](const PF_RationalScale& r) { return r.den ? (float)r.num / (float)r.den : 1.f; };
    rec.dsx = ratio(in_data->downsample_x);
    rec.dsy = ratio(in_data->downsample_y);
    rec.frame = in_data->time_step ? in_data->current_time / in_data->time_step : 0;
    rec.total_frames = in_data->time_step ? in_data->total_time / in_data->time_step : 0;
    rec.time_step = in_data->time_step;
    rec.time_scale = in_data->time_scale;
    rec.time_sec = in_data->time_scale ? (double)in_data->current_time / (double)in_data->time_scale : 0.0;
    rec.ref_width = in_data->width;
    rec.ref_height = in_data->height;
    for (int i = 1; i < desc.num_params; ++i) {
        const ParamSpec& s = desc.params[i - 1];
        const PF_ParamDef* def = params[i];
        if (!def) continue;
        switch (s.type) {
            case ParamType::FloatSlider: rec.v[i] = def->u.fs_d.value; break;
            case ParamType::Popup:       rec.v[i] = (double)def->u.pd.value; break;
            case ParamType::Checkbox:    rec.v[i] = (double)def->u.bd.value; break;
            case ParamType::Angle:       rec.v[i] = def->u.ad.value / 65536.0; break;
            case ParamType::Point:
                rec.v[i] = def->u.td.x_value / 65536.0;
                rec.v2[i] = def->u.td.y_value / 65536.0;
                break;
            case ParamType::Color:
                rec.col[i][0] = def->u.cd.value.red / 255.f;
                rec.col[i][1] = def->u.cd.value.green / 255.f;
                rec.col[i][2] = def->u.cd.value.blue / 255.f;
                break;
            case ParamType::Layer:
            case ParamType::Button:
            case ParamType::AnalysisData:
            case ParamType::GradientStops:
            case ParamType::GroupStart:
            case ParamType::GroupEnd:
                break;
        }
    }
    return PF_Err_NONE;
}

}  // namespace aegl
