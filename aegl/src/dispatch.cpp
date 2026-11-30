// aegl: SmartFX lifecycle dispatch — the sample's flow, factored for reuse.
#include "aegl_internal.h"

#include "AE_GeneralPlug.h"

#include <cstdlib>
#include <cstring>

namespace aegl {
namespace {

PF_Err About(const EffectDesc& desc, PF_InData* in_data, PF_OutData* out_data) {
    (void)in_data;
    PF_SPRINTF(out_data->return_msg, "%s\r%s", desc.display_name, desc.about_text);
    return PF_Err_NONE;
}

PF_Err GlobalSetup(const EffectDesc& desc, PF_InData* in_data, PF_OutData* out_data) {
    out_data->my_version = desc.version;
    out_data->out_flags = desc.out_flags;
    out_data->out_flags2 = desc.out_flags2;

    // Meridian v0 is AE-only. Premiere scans the same MediaCore folder; erroring
    // here makes it skip the effect instead of driving the (absent) legacy path.
    if (in_data->appl_id == 'PrMr') {
        return PF_Err_INVALID_CALLBACK;
    }

    // Hook/flag pairing check: calling GuidMixInPtr without declaring
    // PF_OutFlag2_I_MIX_GUID_DEPENDENCIES is a host error (seen in-host,
    // 2026-07-15). Fail loudly at first load instead of at render: an effect
    // with a time_varying hook must set `time_varying = true` in its manifest.
    if (desc.hooks.time_varying && !(desc.out_flags2 & PF_OutFlag2_I_MIX_GUID_DEPENDENCIES)) {
        PF_SPRINTF(out_data->return_msg,
                   "%s is misconfigured: time_varying hook without "
                   "time_varying=true in effect.toml (I_MIX_GUID_DEPENDENCIES).",
                   desc.display_name);
        return PF_Err_INVALID_CALLBACK;
    }

    // The same kind of pairing for custom UI: a GradientStops param draws and
    // edits itself in the Effect Controls window, which AE only sends events to
    // when PF_OutFlag_CUSTOM_UI is declared (the manifest generator sets it from
    // the param type; it must also match the PiPL). Fail at first load, not in a
    // blank control.
    if (desc.stops && !(desc.out_flags & PF_OutFlag_CUSTOM_UI)) {
        PF_SPRINTF(out_data->return_msg,
                   "%s is misconfigured: a gradient_stops param without PF_OutFlag_CUSTOM_UI.", desc.display_name);
        return PF_Err_INVALID_CALLBACK;
    }

    // The enabled_when rules are delivered by PF_Cmd_UPDATE_PARAMS_UI, which AE sends only to effects that set this
    // flag at GLOBAL_SETUP (the manifest generator sets it whenever a rule exists; it must also match the PiPL).
    // A depth AI item keys the cache on whether the network ran (PreRender), which needs I_MIX_GUID_DEPENDENCIES.
    if (desc.ai_param > 0 && !(desc.out_flags2 & PF_OutFlag2_I_MIX_GUID_DEPENDENCIES)) {
        PF_SPRINTF(out_data->return_msg, "%s is misconfigured: a depth AI item without I_MIX_GUID_DEPENDENCIES.",
                   desc.display_name);
        return PF_Err_INVALID_CALLBACK;
    }
    if ((desc.num_ui_rules > 0 || desc.ai_param > 0) && !(desc.out_flags & PF_OutFlag_SEND_UPDATE_PARAMS_UI)) {
        PF_SPRINTF(out_data->return_msg,
                   "%s is misconfigured: enabled_when rules / a depth AI status without PF_OutFlag_SEND_UPDATE_PARAMS_UI.",
                   desc.display_name);
        return PF_Err_INVALID_CALLBACK;
    }
    // And for an Analyze button: the status line is rewritten from PF_Cmd_UPDATE_PARAMS_UI, which AE only sends to
    // effects that ask for it at GLOBAL_SETUP (and in the PiPL); the render mixes the frame time into the cache key
    // (the analysed path differs per frame while the picture may not), which needs I_MIX_GUID_DEPENDENCIES.
    if (desc.analysis && (!(desc.out_flags & PF_OutFlag_SEND_UPDATE_PARAMS_UI) ||
                          !(desc.out_flags2 & PF_OutFlag2_I_MIX_GUID_DEPENDENCIES))) {
        PF_SPRINTF(out_data->return_msg,
                   "%s is misconfigured: an analysis needs SEND_UPDATE_PARAMS_UI and I_MIX_GUID_DEPENDENCIES.",
                   desc.display_name);
        return PF_Err_INVALID_CALLBACK;
    }
    return PF_Err_NONE;
}

void FreeRecipeBox(void* p) {
    if (p) std::free(p);
}

float RatioToFloat(const PF_RationalScale& r) {
    return r.den ? (float)r.num / (float)r.den : 1.f;
}

// The layer's trimmed span for EffectDesc::span_param (Recipe::span_*): AEGP_GetEffectLayer + AEGP_GetLayerInPoint /
// AEGP_GetLayerDuration in layer time (the effect's own time base), read-only. AE_GeneralPlug.h lists the PF interface
// for PF_Cmd_FRAME_SETUP / RENDER; SMART_PRE_RENDER is the SmartFX frame setup (verified in host: docs/QA_CHECKLIST.md).
// Called only while the effect's span checkbox is on, so an effect at its defaults makes no AEGP call. Any failure
// (or a host without the suites: the mock host unless a test gives it a span) leaves span_known = 0, the fallback.
static void QueryLayerSpan(PF_InData* in_data, Recipe& rec) {
    rec.span_known = 0;
    if (!in_data->pica_basicP) return;
    const AEGP_PFInterfaceSuite1* pfi = nullptr;
    const AEGP_LayerSuite9* ls = nullptr;
    if (in_data->pica_basicP->AcquireSuite(kAEGPPFInterfaceSuite, kAEGPPFInterfaceSuiteVersion1,
                                           (const void**)&pfi) != kSPNoError)
        pfi = nullptr;
    if (in_data->pica_basicP->AcquireSuite(kAEGPLayerSuite, kAEGPLayerSuiteVersion9, (const void**)&ls) != kSPNoError)
        ls = nullptr;
    AEGP_LayerH layer = nullptr;
    A_Time in = {0, 1}, dur = {0, 1};
    if (pfi && ls && pfi->AEGP_GetEffectLayer && ls->AEGP_GetLayerInPoint && ls->AEGP_GetLayerDuration &&
        pfi->AEGP_GetEffectLayer(in_data->effect_ref, &layer) == A_Err_NONE && layer &&
        ls->AEGP_GetLayerInPoint(layer, AEGP_LTimeMode_LayerTime, &in) == A_Err_NONE &&
        ls->AEGP_GetLayerDuration(layer, AEGP_LTimeMode_LayerTime, &dur) == A_Err_NONE && in.scale && dur.scale &&
        dur.value > 0) {
        rec.span_known = 1;
        rec.span_in_sec = (double)in.value / (double)in.scale;
        rec.span_dur_sec = (double)dur.value / (double)dur.scale;
    }
    if (pfi) in_data->pica_basicP->ReleaseSuite(kAEGPPFInterfaceSuite, kAEGPPFInterfaceSuiteVersion1);
    if (ls) in_data->pica_basicP->ReleaseSuite(kAEGPLayerSuite, kAEGPLayerSuiteVersion9);
}

PF_Err PreRender(const EffectDesc& desc, PF_InData* in_data, PF_OutData* out_data,
                 PF_PreRenderExtra* extra) {
    (void)out_data;
    PF_Err err = PF_Err_NONE;

    RecipeBox* box = (RecipeBox*)std::malloc(sizeof(RecipeBox));
    if (!box) return PF_Err_OUT_OF_MEMORY;
    std::memset(box, 0, sizeof(RecipeBox));

    Recipe& rec = box->recipe;
    rec.dsx = RatioToFloat(in_data->downsample_x);
    rec.dsy = RatioToFloat(in_data->downsample_y);
    rec.frame = in_data->time_step ? in_data->current_time / in_data->time_step : 0;
    rec.total_frames = in_data->time_step ? in_data->total_time / in_data->time_step : 0;
    rec.time_sec = in_data->time_scale
                       ? (double)in_data->current_time / (double)in_data->time_scale
                       : 0.0;
    rec.time_step = in_data->time_step;
    rec.time_scale = in_data->time_scale;

    // Seed the layer's full-res dims BEFORE the pad hook: pads that depend on
    // the layer size (global warps pad by the whole layer) need them, and the
    // checkout result that normally supplies ref_width/height comes after the
    // pad. in_data->width/height = full-res source layer size (AE_Effect.h);
    // the checkout overwrites these below with the same (authoritative) values.
    rec.ref_width = in_data->width;
    rec.ref_height = in_data->height;

    err = BuildRecipe(desc, in_data, rec);
    const bool span_on = desc.span_param > 0 && desc.span_param < Recipe::kMaxParams && rec.v[desc.span_param] != 0.0;
    if (!err && span_on) QueryLayerSpan(in_data, rec);

    int pad_x = 0, pad_y = 0;
    if (!err && desc.hooks.pad) desc.hooks.pad(rec, &pad_x, &pad_y);

    // Ask for the input expanded by the apron; the pad may depend on params,
    // never on the request itself (ARCHITECTURE §4, archetype rule).
    PF_RenderRequest req = extra->input->output_request;
    req.rect = ExpandRect(req.rect, pad_x, pad_y);

    PF_CheckoutResult in_result;
    AEFX_CLR_STRUCT(in_result);
    if (!err) {
        err = extra->cb->checkout_layer(in_data->effect_ref, 0 /*input*/, 0 /*checkout id*/,
                                        &req, in_data->current_time, in_data->time_step,
                                        in_data->time_scale, &in_result);
    }

    // Two-input effects: check out the layer param as well (id 1). A
    // disconnected layer yields an empty rect -> render treats B as transparent.
    const int layer_idx = LayerParamIndex(desc);
    PF_CheckoutResult in2_result;
    AEFX_CLR_STRUCT(in2_result);
    if (!err && layer_idx > 0) {
        err = extra->cb->checkout_layer(in_data->effect_ref, layer_idx, 1 /*checkout id*/,
                                        &req, in_data->current_time, in_data->time_step,
                                        in_data->time_scale, &in2_result);
    }

    // Auxiliary layer params (ids kAuxCheckoutId + k): same request and time.
    PF_CheckoutResult aux_result[kMaxAuxLayers];
    for (int k = 0; k < kMaxAuxLayers; ++k) {
        AEFX_CLR_STRUCT(aux_result[k]);
        const int idx = AuxLayerParamIndex(desc, k);
        if (!err && idx > 0) {
            err = extra->cb->checkout_layer(in_data->effect_ref, idx, kAuxCheckoutId + k, &req,
                                            in_data->current_time, in_data->time_step,
                                            in_data->time_scale, &aux_result[k]);
        }
    }

    // TimeOp effects: the input at other times (checkout ids 2..), AE caches
    // them via PF_OutFlag2_AUTOMATIC_WIDE_TIME_INPUT (archetype "time").
    int frame_offsets[kMaxTimeFrames] = {};
    int n_frames = 0;
    PF_CheckoutResult frame_result[kMaxTimeFrames];
    if (!err && desc.time && desc.time->frames) {
        n_frames = desc.time->frames(rec, frame_offsets, kMaxTimeFrames);
        n_frames = n_frames < 0 ? 0 : (n_frames > kMaxTimeFrames ? kMaxTimeFrames : n_frames);
    }
    for (int k = 0; !err && k < n_frames; ++k) {
        AEFX_CLR_STRUCT(frame_result[k]);
        err = extra->cb->checkout_layer(in_data->effect_ref, 0 /*input*/, 2 + k /*checkout id*/, &req,
                                        in_data->current_time + frame_offsets[k] * in_data->time_step,
                                        in_data->time_step, in_data->time_scale, &frame_result[k]);
    }
    // Requested layer params at the same times (a moving matte), same request.
    for (int j = 0; j < kTimeLayerSlots; ++j)
        for (int k = 0; k < kMaxTimeFrames; ++k) rec.frame_layer_rect[j][k] = PF_LRect{0, 0, 0, 0};
    for (int j = 0; !err && j < kTimeLayerSlots; ++j) {
        if (!(desc.time_layers & (1 << j))) continue;
        const int idx = j == 0 ? LayerParamIndex(desc) : AuxLayerParamIndex(desc, j - 1);
        for (int k = 0; !err && idx > 0 && k < n_frames; ++k) {
            PF_CheckoutResult lr;
            AEFX_CLR_STRUCT(lr);
            err = extra->cb->checkout_layer(in_data->effect_ref, idx, kTimeLayerCheckoutId + j * kMaxTimeFrames + k,
                                            &req, in_data->current_time + frame_offsets[k] * in_data->time_step,
                                            in_data->time_step, in_data->time_scale, &lr);
            rec.frame_layer_rect[j][k] = lr.result_rect;
        }
    }

    if (!err) {
        // We can produce wherever padded input exists, clipped to what was asked. An effect that checks out more than
        // its output needs (the whole layer for an analysis) says how far the output really grows (EffectHooks::grow).
        int grow_x = pad_x, grow_y = pad_y;
        if (desc.hooks.grow) desc.hooks.grow(rec, &grow_x, &grow_y);
        PF_LRect result = IntersectRect(ExpandRect(in_result.result_rect, grow_x, grow_y),
                                        extra->input->output_request.rect);
        PF_LRect max_result = ExpandRect(in_result.max_result_rect, grow_x, grow_y);

        rec.in2_rect = in2_result.result_rect;
        rec.has_input2 = (layer_idx > 0 && !IsEmptyRect(in2_result.result_rect)) ? 1 : 0;
        if (rec.has_input2) {
            // Either side of a transition may be visible anywhere it has pixels.
            PF_LRect result_b = IntersectRect(ExpandRect(in2_result.result_rect, grow_x, grow_y),
                                              extra->input->output_request.rect);
            result = UnionRect(result, result_b);
            max_result = UnionRect(max_result,
                                   ExpandRect(in2_result.max_result_rect, grow_x, grow_y));
        }

        // Frames at other times may show pixels where the current one has none.
        for (int k = 0; k < n_frames; ++k) {
            result = UnionRect(result, IntersectRect(ExpandRect(frame_result[k].result_rect, grow_x, grow_y),
                                                     extra->input->output_request.rect));
            max_result = UnionRect(max_result, ExpandRect(frame_result[k].max_result_rect, grow_x, grow_y));
        }
        for (int k = 0; k < kMaxAuxLayers; ++k) {
            rec.aux_rect[k] = aux_result[k].result_rect;
            rec.has_aux[k] = (AuxLayerParamIndex(desc, k) > 0 && !IsEmptyRect(aux_result[k].result_rect)) ? 1 : 0;
        }
        rec.time_step = in_data->time_step;
        rec.n_frames = n_frames;
        for (int k = 0; k < n_frames; ++k) {
            rec.frame_offset[k] = frame_offsets[k];
            rec.frame_rect[k] = frame_result[k].result_rect;
        }

        // Some modes deliberately hold the frame (e.g. blur's Hold Frame edges):
        // the apron is still needed for sampling, but the output must not grow.
        if (desc.hooks.clip_output_to_input && desc.hooks.clip_output_to_input(rec)) {
            result = IntersectRect(in_result.result_rect, extra->input->output_request.rect);
            max_result = in_result.max_result_rect;
        }

        extra->output->result_rect = result;
        extra->output->max_result_rect = max_result;

        rec.in_rect = in_result.result_rect;
        rec.out_rect = result;
        rec.ref_width = in_result.ref_width;
        rec.ref_height = in_result.ref_height;

        if (SupportsFramework(desc.hooks, extra->input->what_gpu)) {
            extra->output->flags |= PF_RenderOutputFlag_GPU_RENDER_POSSIBLE;
        }

        // Time-varying outputs (e.g. animated grain) must mix the frame time
        // into the cache key, or AE will alias identical-input frames. AE
        // verifies BOTH directions of the pairing: GuidMixInPtr called without
        // PF_OutFlag2_I_MIX_GUID_DEPENDENCIES is an error (GlobalSetup rejects
        // that pairing at load), and so is an effect that declares the flag
        // but skips the call in any SMART_PRE_RENDER ("effect missing call to
        // GuidMixInPtr", in-host 2026-10-04: Dust with its drift, flicker and
        // change-every-frame all off). So a flagged effect always calls it:
        // with the time when its output depends on time for these params,
        // with zeros (a constant, which keeps frames cacheable) when it
        // doesn't.
        if (desc.out_flags2 & PF_OutFlag2_I_MIX_GUID_DEPENDENCIES) {
            struct { A_long t, step; A_u_long scale; } guid = {0, 0, 0};
            if (desc.hooks.time_varying && desc.hooks.time_varying(rec)) {
                guid = {in_data->current_time, in_data->time_step, in_data->time_scale};
            }
            if (!desc.analysis && desc.ai_param > 0) {
                // Estimated (AI) chosen: whether the network really ran (1) or the frame fell back to the classical
                // estimate (2) is part of the picture but not of the params, so it is part of the key: a fallback frame
                // (model missing, damaged, still in its retry pause) must not be served once the model works. 0 when
                // another source is chosen. Four 4-byte fields: no padding.
                A_u_long ai = 0;
                if (desc.ai_ensure && desc.ai_param < Recipe::kMaxParams && (int)rec.v[desc.ai_param] == desc.ai_item)
                    ai = desc.ai_ensure() == 3 /* kDepthAiReady */ ? 1u : 2u;
                struct { A_long t, step; A_u_long scale, ai; } g3 = {guid.t, guid.step, guid.scale, ai};
                static_assert(sizeof(g3) == 4 * sizeof(A_u_long), "the mixed-in key must have no padding");
                err = extra->cb->GuidMixInPtr(in_data->effect_ref, sizeof(g3), &g3);
            } else if (!desc.analysis) {
                err = extra->cb->GuidMixInPtr(in_data->effect_ref, sizeof(guid), &guid);
            } else {
                // The analysis this frame depends on (0 when the frame renders live): a new analysis (a different
                // digest) must not be served frames cached from the old one, whatever the host keys its param
                // values on. Five 4-byte fields: no padding (AE hashes the raw bytes, so padding would be noise).
                struct { A_long t, step; A_u_long scale, analysis_lo, analysis_hi; } g2 = {
                    guid.t, guid.step, guid.scale, (A_u_long)(rec.an_guid & 0xFFFFFFFFull),
                    (A_u_long)(rec.an_guid >> 32)};
                static_assert(sizeof(g2) == 5 * sizeof(A_u_long), "the mixed-in key must have no padding");
                err = extra->cb->GuidMixInPtr(in_data->effect_ref, sizeof(g2), &g2);
            }
        }

        // With the span checkbox on (Auto Transition), the frame depends on the layer's span too: a re-trimmed layer
        // must not be served frames cached for the old in / out points; without the span (the fallback), on the
        // layer's length as in_data gives it. An extra GuidMixInPtr call adds to the key (the call above always happens).
        if (!err && span_on) {
            struct { double in_sec, dur_sec; } span = {rec.span_in_sec, rec.span_dur_sec};
            if (!rec.span_known) span = {-1.0, (double)rec.total_frames};
            static_assert(sizeof(span) == 2 * sizeof(double), "the mixed-in key must have no padding");
            err = extra->cb->GuidMixInPtr(in_data->effect_ref, sizeof(span), &span);
        }

        if (!err) {
            extra->output->pre_render_data = box;
            extra->output->delete_pre_render_data_func = FreeRecipeBox;
        }
    }
    if (err) {
        std::free(box);
    }
    return err;
}

// PF_Cmd_ARBITRARY_CALLBACK: the param's id (the uid PF_ADD_ARBITRARY gave it = its AE index) says whose it is.
PF_Err ArbitraryRoute(const EffectDesc& desc, PF_InData* in_data, PF_OutData* out_data, PF_ArbParamsExtra* extra) {
    if (!extra) return PF_Err_NONE;
    const int id = (int)extra->id;
    if (desc.analysis && id >= 1 && id < desc.num_params && desc.params[id - 1].type == ParamType::AnalysisData)
        return AnalysisArbitrary(desc, in_data, out_data, extra);
    return desc.stops ? desc.stops->arbitrary(desc, in_data, out_data, extra) : PF_Err_NONE;
}

PF_Err SmartRender(const EffectDesc& desc, PF_InData* in_data, PF_OutData* out_data,
                   PF_SmartRenderExtra* extra, bool is_gpu) {
    PF_Err err = PF_Err_NONE, err2 = PF_Err_NONE;

    RecipeBox* box = (RecipeBox*)extra->input->pre_render_data;
    if (!box) return PF_Err_INTERNAL_STRUCT_DAMAGED;

    PF_EffectWorld* src = nullptr;
    PF_EffectWorld* dst = nullptr;
    ERR(extra->cb->checkout_layer_pixels(in_data->effect_ref, 0, &src));
    ERR(extra->cb->checkout_output(in_data->effect_ref, &dst));

    const bool want_b = box->recipe.has_input2 != 0;
    PF_EffectWorld* src2 = nullptr;
    if (!err && want_b) {
        ERR(extra->cb->checkout_layer_pixels(in_data->effect_ref, 1, &src2));
    }

    PF_EffectWorld* aux[kMaxAuxLayers] = {};
    for (int k = 0; !err && k < kMaxAuxLayers; ++k) {
        if (box->recipe.has_aux[k]) ERR(extra->cb->checkout_layer_pixels(in_data->effect_ref, kAuxCheckoutId + k, &aux[k]));
    }

    FrameSet frames;
    const int n_frames = box->recipe.n_frames;
    for (int k = 0; !err && k < n_frames; ++k) {
        ERR(extra->cb->checkout_layer_pixels(in_data->effect_ref, 2 + k, &frames.world[k]));
        frames.origin_x[k] = box->recipe.out_rect.left - box->recipe.frame_rect[k].left;
        frames.origin_y[k] = box->recipe.out_rect.top - box->recipe.frame_rect[k].top;
        frames.offset[k] = box->recipe.frame_offset[k];
    }
    frames.n = n_frames;
    frames.layer_mask = desc.time_layers;
    for (int j = 0; !err && j < kTimeLayerSlots; ++j) {
        if (!(desc.time_layers & (1 << j))) continue;
        for (int k = 0; !err && k < n_frames; ++k) {
            const PF_LRect& r = box->recipe.frame_layer_rect[j][k];
            if (IsEmptyRect(r)) continue;
            ERR(extra->cb->checkout_layer_pixels(in_data->effect_ref, kTimeLayerCheckoutId + j * kMaxTimeFrames + k,
                                                 &frames.layer[j][k]));
            frames.layer_origin_x[j][k] = box->recipe.out_rect.left - r.left;
            frames.layer_origin_y[j][k] = box->recipe.out_rect.top - r.top;
        }
    }

    if (!err && src && dst) {
        RenderWorlds w;
        w.src = src;
        w.dst = dst;
        w.origin_x = box->recipe.out_rect.left - box->recipe.in_rect.left;
        w.origin_y = box->recipe.out_rect.top - box->recipe.in_rect.top;
        w.src2 = src2;  // may be null even when requested; effects treat as transparent
        w.origin2_x = src2 ? box->recipe.out_rect.left - box->recipe.in2_rect.left : 0;
        w.origin2_y = src2 ? box->recipe.out_rect.top - box->recipe.in2_rect.top : 0;
        w.frames = &frames;
        for (int k = 0; k < kMaxAuxLayers; ++k) {
            w.aux[k] = aux[k];  // may be null even when requested: absent
            w.aux_origin_x[k] = aux[k] ? box->recipe.out_rect.left - box->recipe.aux_rect[k].left : 0;
            w.aux_origin_y[k] = aux[k] ? box->recipe.out_rect.top - box->recipe.aux_rect[k].top : 0;
        }
        if (is_gpu) {
            err = RenderGpuFramework(desc, in_data, out_data, extra, w, box->recipe);
        } else {
            err = RenderCpuDepths(desc, in_data, out_data, w, box->recipe);
        }
    }

    for (int k = 0; k < n_frames; ++k) {
        ERR2(extra->cb->checkin_layer_pixels(in_data->effect_ref, 2 + k));
    }
    for (int j = 0; j < kTimeLayerSlots; ++j) {
        if (!(desc.time_layers & (1 << j))) continue;
        for (int k = 0; k < n_frames; ++k) {
            if (IsEmptyRect(box->recipe.frame_layer_rect[j][k])) continue;
            ERR2(extra->cb->checkin_layer_pixels(in_data->effect_ref, kTimeLayerCheckoutId + j * kMaxTimeFrames + k));
        }
    }
    for (int k = 0; k < kMaxAuxLayers; ++k) {
        if (box->recipe.has_aux[k]) ERR2(extra->cb->checkin_layer_pixels(in_data->effect_ref, kAuxCheckoutId + k));
    }
    if (want_b) {
        ERR2(extra->cb->checkin_layer_pixels(in_data->effect_ref, 1));
    }
    ERR2(extra->cb->checkin_layer_pixels(in_data->effect_ref, 0));
    return err;
}

}  // namespace

PF_Err DispatchMain(const EffectDesc& desc, PF_Cmd cmd, PF_InData* in_data,
                    PF_OutData* out_data, PF_ParamDef* params[], PF_LayerDef* output,
                    void* extra) {
    (void)output;
    PF_Err err = PF_Err_NONE;
    try {
        switch (cmd) {
            case PF_Cmd_ABOUT:
                err = About(desc, in_data, out_data);
                break;
            case PF_Cmd_GLOBAL_SETUP:
                err = GlobalSetup(desc, in_data, out_data);
                break;
            case PF_Cmd_PARAMS_SETUP:
                err = SetupParams(desc, in_data, out_data);
                break;
            case PF_Cmd_UPDATE_PARAMS_UI:
            case PF_Cmd_USER_CHANGED_PARAM:
                // An Analyze button / status line first (it may change values, e.g. Motion Source), then refresh which
                // params are greyed out (manifest `enabled_when`; a no-op for every effect without rules). The greying
                // is cosmetic, so it runs whatever the analysis returned.
                if (desc.analysis)
                    err = cmd == PF_Cmd_USER_CHANGED_PARAM
                              ? AnalysisUserChanged(desc, in_data, out_data, params, extra)
                              : AnalysisUpdateUi(desc, in_data, out_data, params);
                UpdateParamsUi(desc, in_data, params);
                break;
            case PF_Cmd_ARBITRARY_CALLBACK:
                // Only effects with an arbitrary-data param (GradientStops, AnalysisData) ever receive this; the
                // param's own id says which one this is.
                err = ArbitraryRoute(desc, in_data, out_data, (PF_ArbParamsExtra*)extra);
                break;
            case PF_Cmd_EVENT:
                // Effect Controls window UI (draw / click / drag / cursor); never sent
                // without PF_OutFlag_CUSTOM_UI, which only the stops effects set.
                err = desc.stops ? desc.stops->event(desc, in_data, out_data, params, (PF_EventExtra*)extra)
                                 : PF_Err_NONE;
                break;
            case PF_Cmd_GPU_DEVICE_SETUP:
                err = GpuDeviceSetup(desc, in_data, out_data, (PF_GPUDeviceSetupExtra*)extra);
                break;
            case PF_Cmd_GPU_DEVICE_SETDOWN:
                err = GpuDeviceSetdown(desc, in_data, out_data, (PF_GPUDeviceSetdownExtra*)extra);
                break;
            case PF_Cmd_SMART_PRE_RENDER:
                err = PreRender(desc, in_data, out_data, (PF_PreRenderExtra*)extra);
                break;
            case PF_Cmd_SMART_RENDER:
                err = SmartRender(desc, in_data, out_data, (PF_SmartRenderExtra*)extra, false);
                break;
            case PF_Cmd_SMART_RENDER_GPU:
                err = SmartRender(desc, in_data, out_data, (PF_SmartRenderExtra*)extra, true);
                break;
            case PF_Cmd_RENDER:
                // Legacy path is unreachable: SmartFX-only, and Premiere is
                // rejected at GLOBAL_SETUP. Fail loudly if it ever fires.
                err = PF_Err_INTERNAL_STRUCT_DAMAGED;
                break;
            default:
                break;  // unhandled selectors are fine to ignore
        }
    } catch (PF_Err& thrown) {
        err = thrown;  // never let exceptions cross into AE
    } catch (...) {
        err = PF_Err_INTERNAL_STRUCT_DAMAGED;
    }
    return err;
}

}  // namespace aegl
