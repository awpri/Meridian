// aegl: the Effect Controls UI of the gradient-stops param — PF_Cmd_EVENT glue
// (DRAW / DO_CLICK / DRAG / ADJUST_CURSOR / KEYDOWN) between After Effects and
// the host-agnostic editor model in mrd/gradbar.h. Drawing is DrawBot (the
// SDK's cross-platform 2-D API, so this file is the same on macOS and Windows);
// the Linux verification rig has no UI and builds stops_ui_stub.cpp instead.
//
// How an edit reaches the project: the host hands every event the param's live
// value (a copy it owns). The handlers change that handle in place and set
// PF_ChangeFlag_CHANGED_VALUE on the param — the SDK's documented way to make a
// custom-UI edit a real, undoable / redoable value change (re-render, keyframe
// when the stopwatch is on). Selection and the drag preview are NOT part of the
// value: they live in the Effect Controls context (PF_Context::plugin_state),
// so selecting never creates an undo step or a keyframe. Nothing is global.
//
// Everything here that talks to the host (event field semantics, DrawBot
// coordinate conventions, redraw / undo behaviour) is written from the SDK
// headers and the ColorGrid / Custom_ECW_UI samples and was compiled, but can
// only be confirmed by clicking in After Effects (docs/QA_CHECKLIST.md).
#include <cmath>
#include <cstdio>
#include <cstring>

#include "AE_EffectSuites.h"
#include "AEFX_SuiteHelper.h"
#include "aegl_internal.h"
#include "mrd/gradbar.h"

namespace aegl {
namespace {

// ---------------------------------------------------------------- host plumbing

// Optional suites: acquired quietly (a missing one just disables that feature;
// AEFX_AcquireSuite would also raise an error dialog).
template <class T>
T* AcquireQuiet(PF_InData* in_data, const char* name, int32_t version) {
    const void* s = nullptr;
    if (in_data->pica_basicP) (*in_data->pica_basicP->AcquireSuite)(name, version, &s);
    return const_cast<T*>(static_cast<const T*>(s));
}
void ReleaseQuiet(PF_InData* in_data, const char* name, int32_t version) {
    if (in_data->pica_basicP) (*in_data->pica_basicP->ReleaseSuite)(name, version);
}

struct DrawSuites {
    PF_InData* in_data;
    PF_OutData* out_data;
    DRAWBOT_Suites s;
    bool ok;
    DrawSuites(PF_InData* in, PF_OutData* out) : in_data(in), out_data(out), s(), ok(false) {
        ok = AEFX_AcquireDrawbotSuites(in_data, out_data, &s) == PF_Err_NONE;
    }
    ~DrawSuites() {
        if (ok) AEFX_ReleaseDrawbotSuites(in_data, out_data);
    }
    DrawSuites(const DrawSuites&) = delete;
    DrawSuites& operator=(const DrawSuites&) = delete;
};

// Editor state in the host's per-window context: zero-initialised memory reads
// as "nothing selected, not dragging" (stored +1 so 0 means none).
mrd::GradEdit LoadEdit(PF_ContextH ctx) {
    mrd::GradEdit e = mrd::GradEditNone();
    if (ctx && *ctx) {
        const A_intptr_t* st = (*ctx)->plugin_state;
        e.selected = (int)st[0] - 1;
        e.dragging = (int)st[1] - 1;
        e.drag_out = (int)st[2] != 0;
    }
    return e;
}
void StoreEdit(PF_ContextH ctx, const mrd::GradEdit& e) {
    if (!ctx || !*ctx) return;
    A_intptr_t* st = (*ctx)->plugin_state;
    st[0] = (A_intptr_t)(e.selected + 1);
    st[1] = (A_intptr_t)(e.dragging + 1);
    st[2] = (A_intptr_t)(e.drag_out ? 1 : 0);
}

// The gradient-stops param this event is for (null if it is not one of ours).
PF_ParamDef* EventParam(const EffectDesc& desc, PF_ParamDef* params[], PF_EventExtra* ev) {
    if (!params) return nullptr;
    const int idx = (int)ev->effect_win.index;
    if (idx < 1 || idx >= desc.num_params) return nullptr;
    if (desc.params[idx - 1].type != ParamType::GradientStops) return nullptr;
    PF_ParamDef* p = params[idx];
    return (p && p->param_type == PF_Param_ARBITRARY_DATA) ? p : nullptr;
}

mrd::GradBarLayout LayoutOf(const PF_EventExtra* ev) {
    const PF_UnionableRect& f = ev->effect_win.current_frame;
    return mrd::GradBarLayoutFor((float)f.left, (float)f.top, (float)f.right, (float)f.bottom);
}

void Invalidate(PF_InData* in_data, PF_EventExtra* ev) {
    PFAppSuite4* app = AcquireQuiet<PFAppSuite4>(in_data, kPFAppSuite, kPFAppSuiteVersion4);
    if (!app) return;
    PF_Rect r = ev->effect_win.current_frame;
    app->PF_InvalidateRect(ev->contextH, &r);
    ReleaseQuiet(in_data, kPFAppSuite, kPFAppSuiteVersion4);
}

// The standard After Effects colour picker (modal), for the selected stop.
// True when the user picked a colour (false on Cancel / no suite).
bool PickColor(PF_InData* in_data, mrd::GradStops& g, const mrd::GradEdit& e) {
    if (e.selected < 0 || e.selected >= g.n) return false;
    PFAppSuite4* app = AcquireQuiet<PFAppSuite4>(in_data, kPFAppSuite, kPFAppSuiteVersion4);
    if (!app) return false;
    PF_PixelFloat start, picked;
    start.alpha = 1.f;
    start.red = g.s[e.selected].r;
    start.green = g.s[e.selected].g;
    start.blue = g.s[e.selected].b;
    picked = start;
    // use_ws_to_monitor_xform: the colour is used in rendering (working space).
    const PF_Err err = app->PF_AppColorPickerDialog("Gradient Stop Color", &start, TRUE, &picked);
    ReleaseQuiet(in_data, kPFAppSuite, kPFAppSuiteVersion4);
    if (err != PF_Err_NONE) return false;  // PF_Interrupt_CANCEL
    mrd::GradBarApplyColor(g, e, picked.red, picked.green, picked.blue);
    return true;
}

// ---------------------------------------------------------------- drawing

DRAWBOT_ColorRGBA Col(float r, float g, float b, float a = 1.f) {
    DRAWBOT_ColorRGBA c;
    c.red = r;
    c.green = g;
    c.blue = b;
    c.alpha = a;
    return c;
}
DRAWBOT_RectF32 Rect(float l, float t, float w, float h) {
    DRAWBOT_RectF32 r;
    r.left = l;
    r.top = t;
    r.width = w;
    r.height = h;
    return r;
}

// A colour over the editor's checkerboard cell (so alpha stays visible).
void OverChecker(const mrd::F4& c, bool dark_cell, float out[3]) {
    const float base = dark_cell ? 0.50f : 0.78f;
    out[0] = base * (1.f - c.a) + c.r * c.a;
    out[1] = base * (1.f - c.a) + c.g * c.a;
    out[2] = base * (1.f - c.a) + c.b * c.a;
}

void PaintChecked(DRAWBOT_SurfaceSuiteCurrent* surf, DRAWBOT_SurfaceRef sr, const mrd::F4& c, float x, float y,
                  float w, float h, float origin_x) {
    if (c.a >= 0.999f) {
        const DRAWBOT_ColorRGBA col = Col(c.r, c.g, c.b);
        const DRAWBOT_RectF32 r = Rect(x, y, w, h);
        surf->PaintRect(sr, &col, &r);
        return;
    }
    const int cell = 8;  // checkerboard cell, px
    const int rows = (int)std::ceil(h / (float)cell);
    for (int row = 0; row < rows; ++row) {
        const bool dark = ((((int)std::floor((x - origin_x) / (float)cell)) + row) & 1) != 0;
        float rgb[3];
        OverChecker(c, dark, rgb);
        const DRAWBOT_ColorRGBA col = Col(rgb[0], rgb[1], rgb[2]);
        const float ry = y + (float)(row * cell);
        const DRAWBOT_RectF32 r = Rect(x, ry, w, std::fmin((float)cell, y + h - ry));
        surf->PaintRect(sr, &col, &r);
    }
}

void MarkerPath(DRAWBOT_PathSuiteCurrent* path, DRAWBOT_PathRef p, float mx, const mrd::GradBarLayout& l) {
    const float hw = mrd::kGradMarkerHalfWidth, top = l.bar_b + 1.f, shoulder = l.bar_b + 7.f, bot = l.bar_b + 15.f;
    path->MoveTo(p, mx, top);
    path->LineTo(p, mx + hw, shoulder);
    path->LineTo(p, mx + hw, bot);
    path->LineTo(p, mx - hw, bot);
    path->LineTo(p, mx - hw, shoulder);
    path->Close(p);
}

// "0.0%" .. "100.0%" with integer arithmetic only (no printf of floats: the
// label must not depend on the C locale).
int Percent(char* buf, size_t cap, float v01) {
    const int t = (int)std::lround(v01 * 1000.f);
    return std::snprintf(buf, cap, "%d.%d%%", t / 10, t % 10);
}

void DrawControl(PF_InData* in_data, PF_OutData* out_data, PF_EventExtra* ev, const mrd::GradStops& g,
                 const mrd::GradEdit& e) {
    DrawSuites su(in_data, out_data);
    if (!su.ok) return;
    DRAWBOT_DrawRef dref = nullptr;
    PF_EffectCustomUISuite1* cu =
        AcquireQuiet<PF_EffectCustomUISuite1>(in_data, kPFEffectCustomUISuite, kPFEffectCustomUISuiteVersion1);
    if (cu) {
        (*cu->PF_GetDrawingReference)(ev->contextH, &dref);
        ReleaseQuiet(in_data, kPFEffectCustomUISuite, kPFEffectCustomUISuiteVersion1);
    }
    if (!dref) return;
    DRAWBOT_SupplierRef supplier = nullptr;
    DRAWBOT_SurfaceRef surface = nullptr;
    if (su.s.drawbot_suiteP->GetSupplier(dref, &supplier) != 0 || su.s.drawbot_suiteP->GetSurface(dref, &surface) != 0) return;

    // Theme colours (text); neutral fallbacks if the app suite is missing.
    float text_rgb[3] = {0.85f, 0.85f, 0.85f};
    if (PFAppSuite4* app = AcquireQuiet<PFAppSuite4>(in_data, kPFAppSuite, kPFAppSuiteVersion4)) {
        PF_App_Color tc;
        std::memset(&tc, 0, sizeof(tc));
        if (app->PF_AppGetColor(PF_App_Color_TEXT, &tc) == PF_Err_NONE) {
            text_rgb[0] = (float)tc.red / 65535.f;
            text_rgb[1] = (float)tc.green / 65535.f;
            text_rgb[2] = (float)tc.blue / 65535.f;
        }
        ReleaseQuiet(in_data, kPFAppSuite, kPFAppSuiteVersion4);
    }

    const mrd::GradBarLayout l = LayoutOf(ev);
    DRAWBOT_SurfaceSuiteCurrent* surf = su.s.surface_suiteP;

    // Bar: a dark frame, then 2 px slices of the gradient (DrawBot has solid
    // brushes only, no gradient fill), over a checkerboard where it is not opaque.
    {
        const DRAWBOT_ColorRGBA frame = Col(0.06f, 0.06f, 0.06f);
        const DRAWBOT_RectF32 fr = Rect(l.bar_l - 1.f, l.bar_t - 1.f, (l.bar_r - l.bar_l) + 2.f, mrd::kGradBarHeight + 2.f);
        surf->PaintRect(surface, &frame, &fr);
        const float width = l.bar_r - l.bar_l;
        for (float x = l.bar_l; x < l.bar_r; x += 2.f) {
            const float w = std::fmin(2.f, l.bar_r - x);
            const mrd::F4 c = mrd::GradSample(g, (x + 0.5f * w - l.bar_l) / width, false);
            PaintChecked(surf, surface, c, x, l.bar_t, w, mrd::kGradBarHeight, l.bar_l);
        }
    }

    // Markers: unselected first, the selected on top; a stop being dragged off
    // the control is faded (releasing there deletes it).
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < g.n; ++i) {
            if ((i == e.selected) != (pass == 1)) continue;
            const float mx = mrd::GradBarX(l, g.s[i].pos);
            const bool fade = e.drag_out && i == e.dragging;
            DRAWBOT_PathP path(su.s.supplier_suiteP, supplier);
            MarkerPath(su.s.path_suiteP, path, mx, l);
            const DRAWBOT_ColorRGBA fill = Col(g.s[i].r, g.s[i].g, g.s[i].b, fade ? 0.3f : 1.f);
            DRAWBOT_BrushP brush(su.s.supplier_suiteP, supplier, &fill);
            surf->FillPath(surface, brush, path, kDRAWBOT_FillType_Default);
            const bool sel = i == e.selected;
            const DRAWBOT_ColorRGBA line = sel ? Col(1.f, 1.f, 1.f, fade ? 0.4f : 1.f) : Col(0.05f, 0.05f, 0.05f, fade ? 0.4f : 1.f);
            DRAWBOT_PenP pen(su.s.supplier_suiteP, supplier, &line, sel ? 2.f : 1.f);
            surf->StrokePath(surface, pen, path);
        }
    }

    // Selected-stop swatch + label.
    {
        const DRAWBOT_ColorRGBA frame = Col(0.06f, 0.06f, 0.06f);
        const DRAWBOT_RectF32 fr = Rect(l.sw_l - 1.f, l.sw_t - 1.f, (l.sw_r - l.sw_l) + 2.f, (l.sw_b - l.sw_t) + 2.f);
        surf->PaintRect(surface, &frame, &fr);
        char label[96];
        if (e.selected >= 0 && e.selected < g.n) {
            const mrd::GradStop& s = g.s[e.selected];
            mrd::F4 c;
            c.r = s.r;
            c.g = s.g;
            c.b = s.b;
            c.a = s.a;
            PaintChecked(surf, surface, c, l.sw_l, l.sw_t, l.sw_r - l.sw_l, l.sw_b - l.sw_t, l.sw_l);
            char pos[24], alpha[24];
            Percent(pos, sizeof pos, s.pos);
            Percent(alpha, sizeof alpha, s.a);
            std::snprintf(label, sizeof label, "Stop %d of %d at %s, alpha %s (swatch: colour)", e.selected + 1, g.n, pos, alpha);
        } else {
            const DRAWBOT_ColorRGBA empty = Col(0.3f, 0.3f, 0.3f);
            const DRAWBOT_RectF32 er = Rect(l.sw_l, l.sw_t, l.sw_r - l.sw_l, l.sw_b - l.sw_t);
            surf->PaintRect(surface, &empty, &er);
            std::snprintf(label, sizeof label, "%d stops: click the bar to add, drag to move", g.n);
        }
        float font_size = 0.f;
        su.s.supplier_suiteP->GetDefaultFontSize(supplier, &font_size);
        DRAWBOT_FontP font(su.s.supplier_suiteP, supplier, font_size > 0.f ? font_size : 11.f);
        const DRAWBOT_ColorRGBA tcol = Col(text_rgb[0], text_rgb[1], text_rgb[2]);
        DRAWBOT_BrushP tbrush(su.s.supplier_suiteP, supplier, &tcol);
        DRAWBOT_UTF16Char wide[96];
        size_t n = 0;
        for (; label[n] && n + 1 < sizeof(wide) / sizeof(wide[0]); ++n) wide[n] = (DRAWBOT_UTF16Char)(unsigned char)label[n];
        wide[n] = 0;
        const DRAWBOT_PointF32 origin = {l.text_x, l.text_y};
        const float avail = l.right - l.text_x - 6.f;
        surf->DrawString(surface, tbrush, font, wide, &origin, kDRAWBOT_TextAlignment_Left,
                         avail > 20.f ? kDRAWBOT_TextTruncation_EndEllipsis : kDRAWBOT_TextTruncation_None,
                         avail > 20.f ? avail : 0.f);
    }
}

// ---------------------------------------------------------------- events

// Publishes an edit made to a copy of the value: write it back into the live
// handle and flag the param changed (host: undoable value change + re-render).
void Commit(PF_InData* in_data, PF_ParamDef* p, const mrd::GradStops& g) {
    if (WriteStopsHandle(in_data, p->u.arb_d.value, g)) p->uu.change_flags |= PF_ChangeFlag_CHANGED_VALUE;
}

PF_Err DoClick(const EffectDesc& desc, PF_InData* in_data, PF_ParamDef* params[], PF_EventExtra* ev) {
    PF_ParamDef* p = EventParam(desc, params, ev);
    if (!p || ev->effect_win.area != PF_EA_CONTROL) return PF_Err_NONE;
    mrd::GradStops g;
    if (!ReadStopsHandle(in_data, p->u.arb_d.value, &g)) return PF_Err_NONE;
    mrd::GradEdit e = LoadEdit(ev->contextH);
    mrd::GradEditClamp(g, e);
    const mrd::GradBarLayout l = LayoutOf(ev);
    const PF_Point pt = ev->u.do_click.screen_point;
    const bool alt = (ev->u.do_click.modifiers & PF_Mod_OPT_ALT_KEY) != 0;
    int r = mrd::GradBarMouseDown(g, l, e, (float)pt.h, (float)pt.v, (int)ev->u.do_click.num_clicks, alt);
    bool changed = (r & mrd::kGradEditChanged) != 0;
    if (r & mrd::kGradEditPickColor) {
        if (PickColor(in_data, g, e)) changed = true;
        e.dragging = -1;  // the modal dialog swallowed the mouse-up: no drag follows
    }
    if (changed) Commit(in_data, p, g);
    StoreEdit(ev->contextH, e);
    if (e.dragging >= 0) {
        ev->u.do_click.send_drag = TRUE;  // we want PF_Event_DRAG until the button goes up
        ev->u.do_click.continue_refcon[0] = (A_intptr_t)(e.dragging + 1);
        ev->u.do_click.continue_refcon[1] = (A_intptr_t)(e.selected + 1);
    }
    Invalidate(in_data, ev);
    ev->evt_out_flags |= PF_EO_HANDLED_EVENT | PF_EO_UPDATE_NOW;
    return PF_Err_NONE;
}

PF_Err DoDrag(const EffectDesc& desc, PF_InData* in_data, PF_ParamDef* params[], PF_EventExtra* ev) {
    PF_ParamDef* p = EventParam(desc, params, ev);
    if (!p || ev->effect_win.area != PF_EA_CONTROL) return PF_Err_NONE;
    mrd::GradStops g;
    if (!ReadStopsHandle(in_data, p->u.arb_d.value, &g)) return PF_Err_NONE;
    mrd::GradEdit e = LoadEdit(ev->contextH);
    // The drag's own bookkeeping (carried from the click) wins over the context
    // copy, which is only what DRAW reads.
    e.dragging = (int)ev->u.do_click.continue_refcon[0] - 1;
    e.selected = (int)ev->u.do_click.continue_refcon[1] - 1;
    mrd::GradEditClamp(g, e);
    const mrd::GradBarLayout l = LayoutOf(ev);
    const PF_Point pt = ev->u.do_click.screen_point;
    const bool last = ev->u.do_click.last_time != 0;
    const int r = mrd::GradBarMouseDrag(g, l, e, (float)pt.h, (float)pt.v, last);
    if (r & mrd::kGradEditChanged) Commit(in_data, p, g);
    StoreEdit(ev->contextH, e);
    ev->u.do_click.continue_refcon[0] = (A_intptr_t)(e.dragging + 1);
    ev->u.do_click.continue_refcon[1] = (A_intptr_t)(e.selected + 1);
    ev->u.do_click.send_drag = last ? FALSE : TRUE;  // keep the drag going until the button is up (the CCU sample's pattern)
    if (r) {
        Invalidate(in_data, ev);
        ev->evt_out_flags |= PF_EO_HANDLED_EVENT | PF_EO_UPDATE_NOW;
    } else {
        ev->evt_out_flags |= PF_EO_HANDLED_EVENT;
    }
    return PF_Err_NONE;
}

PF_Err DoKey(const EffectDesc& desc, PF_InData* in_data, PF_ParamDef* params[], PF_EventExtra* ev) {
    // Delete / Backspace remove the selected stop. (The Effect Controls window
    // may not route key events to a control; the model also deletes by Option-click and drag-out.)
    const PF_KeyCode code = ev->u.key_down.keycode;
    if (PF_KEYCODE_IS_PRINTABLE(code)) return PF_Err_NONE;
    const unsigned control = (unsigned)(code & 0xFFFFu);
    if (control != (unsigned)PF_ControlCode_Delete && control != (unsigned)PF_ControlCode_Backspace) return PF_Err_NONE;
    PF_ParamDef* p = EventParam(desc, params, ev);
    if (!p) return PF_Err_NONE;
    mrd::GradStops g;
    if (!ReadStopsHandle(in_data, p->u.arb_d.value, &g)) return PF_Err_NONE;
    mrd::GradEdit e = LoadEdit(ev->contextH);
    mrd::GradEditClamp(g, e);
    const int r = mrd::GradBarDeleteKey(g, e);
    if (r & mrd::kGradEditChanged) {
        Commit(in_data, p, g);
        StoreEdit(ev->contextH, e);
        Invalidate(in_data, ev);
        ev->evt_out_flags |= PF_EO_HANDLED_EVENT | PF_EO_UPDATE_NOW;
    }
    return PF_Err_NONE;
}

PF_Err DoCursor(const EffectDesc& desc, PF_InData* in_data, PF_ParamDef* params[], PF_EventExtra* ev) {
    PF_ParamDef* p = EventParam(desc, params, ev);
    if (!p || ev->effect_win.area != PF_EA_CONTROL) return PF_Err_NONE;
    mrd::GradStops g;
    if (!ReadStopsHandle(in_data, p->u.arb_d.value, &g)) return PF_Err_NONE;
    const PF_Point pt = ev->u.adjust_cursor.screen_point;
    const mrd::GradHit h = mrd::GradBarHitTest(g, LayoutOf(ev), (float)pt.h, (float)pt.v);
    if (h.kind == mrd::kGradHitMarker) {
        ev->u.adjust_cursor.set_cursor =
            (ev->u.adjust_cursor.modifiers & PF_Mod_OPT_ALT_KEY) ? PF_Cursor_PEN_DELETE : PF_Cursor_FINGER_POINTER;
    } else if (h.kind == mrd::kGradHitBar) {
        ev->u.adjust_cursor.set_cursor = PF_Cursor_PEN_ADD;
    } else if (h.kind == mrd::kGradHitSwatch) {
        ev->u.adjust_cursor.set_cursor = PF_Cursor_EYEDROPPER;
    }
    return PF_Err_NONE;
}

PF_Err DoDraw(const EffectDesc& desc, PF_InData* in_data, PF_OutData* out_data, PF_ParamDef* params[], PF_EventExtra* ev) {
    PF_ParamDef* p = EventParam(desc, params, ev);
    if (!p || ev->effect_win.area != PF_EA_CONTROL) return PF_Err_NONE;
    mrd::GradStops g;
    ReadStopsHandle(in_data, p->u.arb_d.value, &g);  // the default set when the handle is unusable
    mrd::GradEdit e = LoadEdit(ev->contextH);
    mrd::GradEditClamp(g, e);
    DrawControl(in_data, out_data, ev, g, e);
    ev->evt_out_flags = PF_EO_HANDLED_EVENT;
    return PF_Err_NONE;
}

}  // namespace

PF_Err StopsUiEvent(const EffectDesc& desc, PF_InData* in_data, PF_OutData* out_data, PF_ParamDef* params[],
                    PF_EventExtra* ev) {
    if (!ev) return PF_Err_NONE;
    try {
        switch (ev->e_type) {
            case PF_Event_NEW_CONTEXT:
                StoreEdit(ev->contextH, mrd::GradEditNone());
                return PF_Err_NONE;
            case PF_Event_DRAW:
                return DoDraw(desc, in_data, out_data, params, ev);
            case PF_Event_DO_CLICK:
                return DoClick(desc, in_data, params, ev);
            case PF_Event_DRAG:
                return DoDrag(desc, in_data, params, ev);
            case PF_Event_KEYDOWN:
                return DoKey(desc, in_data, params, ev);
            case PF_Event_ADJUST_CURSOR:
                return DoCursor(desc, in_data, params, ev);
            default:
                return PF_Err_NONE;  // ACTIVATE / DEACTIVATE / IDLE / CLOSE_CONTEXT: nothing to do
        }
    } catch (...) {
        return PF_Err_NONE;  // a DrawBot failure must not become an After Effects error dialog
    }
}

}  // namespace aegl
