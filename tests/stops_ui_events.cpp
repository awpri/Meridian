// stops_ui_events: drives the Effect Controls glue of MRD Gradient Stops
// (aegl/src/stops_ui.cpp, the real DrawBot build — not the Linux stub) through
// aegl::DispatchMain with synthetic PF_Cmd_EVENT calls, against a minimal fake
// host: a handle table (host_new_handle & co) and a SweetPea that has NO suites,
// so everything that needs After Effects' UI services (DrawBot, the colour
// picker, PF_InvalidateRect) takes its documented "suite missing" path.
//
// What this proves, without After Effects: the event decoding (frame, click
// point, modifiers, drag refcon, last_time), that an edit is written into the
// live arbitrary-data handle and flagged PF_ChangeFlag_CHANGED_VALUE (the host's
// undo / keyframe hook), that selection lives in the context's plugin_state and
// never in the value, drag / drag-out / Option-click / Delete behaviour end to
// end, the cursor, and that DRAW with no DrawBot is harmless. What it cannot
// prove: how After Effects delivers those events, the DrawBot coordinate
// conventions, the look of the control (docs/QA_CHECKLIST.md, gradient stops).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

#include "aegl/aegl.h"
#include "mrd/gradbar.h"
#include "mrd/gradstops.h"

namespace {

int g_checks = 0, g_fails = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        ++g_checks;                                                                       \
        if (!(cond)) {                                                                    \
            ++g_fails;                                                                    \
            std::printf("  FAIL line %d: %s\n", __LINE__, #cond);                         \
        }                                                                                 \
    } while (0)

// ------------------------------------------------------------------ fake host

std::map<PF_Handle, size_t> g_handles;

PF_Handle HostNew(A_u_longlong size) {
    PF_Handle h = reinterpret_cast<PF_Handle>(std::malloc(sizeof(void*)));
    *reinterpret_cast<void**>(h) = std::calloc(1, size ? (size_t)size : 1);
    g_handles[h] = (size_t)size;
    return h;
}
void* HostLock(PF_Handle h) { return g_handles.count(h) ? *reinterpret_cast<void**>(h) : nullptr; }
void HostUnlock(PF_Handle) {}
void HostDispose(PF_Handle h) {
    if (!g_handles.count(h)) return;
    std::free(*reinterpret_cast<void**>(h));
    std::free(h);
    g_handles.erase(h);
}
A_u_longlong HostSize(PF_Handle h) { return g_handles.count(h) ? (A_u_longlong)g_handles[h] : 0; }
int HostSprintf(A_char* dst, const A_char* fmt, ...) {
    (void)fmt;
    dst[0] = '\0';
    return 0;
}
SPErr NoSuite(const char*, int32, const void** suite) {
    if (suite) *suite = nullptr;
    return (SPErr)1;
}
SPErr ReleaseNothing(const char*, int32) { return 0; }

struct FakeHost {
    PF_UtilCallbacks utils;
    SPBasicSuite basic;
    PF_InData in;
    PF_OutData out;
    FakeHost() {
        std::memset(&utils, 0, sizeof utils);
        utils.host_new_handle = HostNew;
        utils.host_lock_handle = HostLock;
        utils.host_unlock_handle = HostUnlock;
        utils.host_dispose_handle = HostDispose;
        utils.host_get_handle_size = HostSize;
        utils.ansi.sprintf = HostSprintf;
        std::memset(&basic, 0, sizeof basic);
        basic.AcquireSuite = NoSuite;
        basic.ReleaseSuite = ReleaseNothing;
        std::memset(&in, 0, sizeof in);
        std::memset(&out, 0, sizeof out);
        in.utils = &utils;
        in.pica_basicP = &basic;
    }
};

// A one-param effect: [0] input layer, [1] shape (popup), [2] the gradient.
constexpr float kDefault[] = {0.f, 0.f, 0.f, 0.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
aegl::ParamSpec MakeSpec(aegl::ParamType t, const char* label) {
    aegl::ParamSpec s;
    std::memset(&s, 0, sizeof s);
    s.type = t;
    s.label = label;
    return s;
}

const int kGradIdx = 2;  // AE index of the gradient-stops param

PF_Err Event(const aegl::EffectDesc& desc, FakeHost& h, PF_ParamDef* params[], PF_EventExtra& ev) {
    return aegl::DispatchMain(desc, PF_Cmd_EVENT, &h.in, &h.out, params, nullptr, &ev);
}

// ---------------------------------------------------------------- a session

struct Session {
    FakeHost host;
    aegl::ParamSpec specs[2];
    aegl::EffectDesc desc;
    PF_ParamDef defs[3];
    PF_ParamDef* params[3];
    PF_Context ctx;
    PF_ContextPtr ctx_ptr;
    PF_ContextH ctxH;
    PF_Handle value;
    int frame_l = 100, frame_t = 50, frame_r = 400, frame_b = 122;  // the control's frame in window px

    Session() {
        specs[0] = MakeSpec(aegl::ParamType::Popup, "Shape");
        specs[1] = MakeSpec(aegl::ParamType::GradientStops, "Gradient");
        specs[1].stops_default = kDefault;
        specs[1].stops_count = 2;
        specs[1].ui_height = 72;
        std::memset(&desc, 0, sizeof desc);
        desc.display_name = "test";
        desc.params = specs;
        desc.num_params = 3;
        desc.stops = &aegl::kStopsHooks;
        std::memset(defs, 0, sizeof defs);
        defs[kGradIdx].param_type = PF_Param_ARBITRARY_DATA;
        // The host's value of the param: made through the effect's own NEW handler.
        PF_ArbParamsExtra e;
        std::memset(&e, 0, sizeof e);
        e.which_function = PF_Arbitrary_NEW_FUNC;
        e.id = kGradIdx;
        e.u.new_func_params.arbPH = &value;
        value = nullptr;
        CHECK(aegl::DispatchMain(desc, PF_Cmd_ARBITRARY_CALLBACK, &host.in, &host.out, nullptr, nullptr, &e) == PF_Err_NONE);
        defs[kGradIdx].u.arb_d.value = value;
        params[0] = &defs[0];
        params[1] = &defs[1];
        params[2] = &defs[2];
        std::memset(&ctx, 0, sizeof ctx);
        ctx.magic = PF_CONTEXT_MAGIC;
        ctx.w_type = PF_Window_EFFECT;
        ctx_ptr = &ctx;
        ctxH = &ctx_ptr;
        // NEW_CONTEXT first, like the host.
        PF_EventExtra ev = Base(PF_Event_NEW_CONTEXT);
        CHECK(Event(desc, host, nullptr, ev) == PF_Err_NONE);
    }
    ~Session() { HostDispose(value); }

    PF_EventExtra Base(PF_EventType t) {
        PF_EventExtra ev;
        std::memset(&ev, 0, sizeof ev);
        ev.contextH = ctxH;
        ev.e_type = t;
        ev.effect_win.index = kGradIdx;
        ev.effect_win.area = PF_EA_CONTROL;
        ev.effect_win.current_frame.left = frame_l;
        ev.effect_win.current_frame.top = frame_t;
        ev.effect_win.current_frame.right = frame_r;
        ev.effect_win.current_frame.bottom = frame_b;
        return ev;
    }
    mrd::GradBarLayout Layout() const { return mrd::GradBarLayoutFor((float)frame_l, (float)frame_t, (float)frame_r, (float)frame_b); }
    mrd::GradStops Value() {
        mrd::GradStops g;
        CHECK(aegl::kStopsHooks.read(&host.in, value, &g) == PF_Err_NONE);
        return g;
    }
    // One host event of each kind.
    PF_EventExtra Click(float x, float y, int clicks = 1, int mods = 0) {
        PF_EventExtra ev = Base(PF_Event_DO_CLICK);
        ev.u.do_click.screen_point.h = (A_short)x;
        ev.u.do_click.screen_point.v = (A_short)y;
        ev.u.do_click.num_clicks = clicks;
        ev.u.do_click.modifiers = mods;
        defs[kGradIdx].uu.change_flags = 0;  // the host clears it before each event
        CHECK(Event(desc, host, params, ev) == PF_Err_NONE);
        return ev;
    }
    PF_EventExtra Drag(const PF_EventExtra& click, float x, float y, bool last) {
        PF_EventExtra ev = Base(PF_Event_DRAG);
        ev.u.do_click.screen_point.h = (A_short)x;
        ev.u.do_click.screen_point.v = (A_short)y;
        ev.u.do_click.last_time = last ? TRUE : FALSE;
        std::memcpy(ev.u.do_click.continue_refcon, click.u.do_click.continue_refcon, sizeof ev.u.do_click.continue_refcon);
        defs[kGradIdx].uu.change_flags = 0;
        CHECK(Event(desc, host, params, ev) == PF_Err_NONE);
        return ev;
    }
    bool Changed() const { return (defs[kGradIdx].uu.change_flags & PF_ChangeFlag_CHANGED_VALUE) != 0; }
};

bool Valid(const mrd::GradStops& g) {
    if (g.n < mrd::kMinGradStops || g.n > mrd::kMaxGradStops) return false;
    for (int i = 1; i < g.n; ++i)
        if (g.s[i].pos < g.s[i - 1].pos) return false;
    return true;
}

}  // namespace

int main() {
    // ---- the host's arbitrary value starts as the param default
    {
        Session s;
        const mrd::GradStops g = s.Value();
        CHECK(g.n == 2 && g.s[0].pos == 0.f && g.s[1].pos == 1.f);
    }

    // ---- click on the bar adds a stop, selects it, asks for the drag; value + flag reach the host handle
    {
        Session s;
        const mrd::GradBarLayout l = s.Layout();
        const float y = l.bar_t + 10.f;
        PF_EventExtra c = s.Click(mrd::GradBarX(l, 0.25f), y);
        CHECK(s.Changed());
        CHECK((c.evt_out_flags & PF_EO_HANDLED_EVENT) != 0);
        CHECK(c.u.do_click.send_drag == TRUE);
        const mrd::GradStops g = s.Value();
        CHECK(g.n == 3 && Valid(g));
        CHECK(std::fabs(g.s[1].pos - 0.25f) < 0.01f);
        CHECK(std::fabs(g.s[1].r - 0.25f) < 0.01f);  // the colour the black-to-white curve had there
        // The selection is context state, not value: it survives in plugin_state.
        CHECK(s.ctx.plugin_state[0] == 2);  // stored +1: stop index 1 selected

        // Drag it right, past nothing, then release inside the control.
        PF_EventExtra d = s.Drag(c, mrd::GradBarX(l, 0.6f), y, false);
        CHECK(s.Changed() && (d.evt_out_flags & PF_EO_HANDLED_EVENT) != 0);
        CHECK(d.u.do_click.send_drag == TRUE);  // more drag events wanted until the button is up
        CHECK(std::fabs(s.Value().s[1].pos - 0.6f) < 0.01f);
        d = s.Drag(d, mrd::GradBarX(l, 0.7f), y, true);
        CHECK(s.Changed() && std::fabs(s.Value().s[1].pos - 0.7f) < 0.01f && s.Value().n == 3);
        CHECK(d.u.do_click.send_drag == FALSE);  // the last one ends it
        CHECK(s.ctx.plugin_state[1] == 0);  // drag over: nothing dragging
        CHECK(s.ctx.plugin_state[0] == 2);  // still selected
    }

    // ---- a click on empty space outside the control's widgets changes nothing
    {
        Session s;
        const mrd::GradBarLayout l = s.Layout();
        PF_EventExtra c = s.Click(l.bar_l, (float)s.frame_b + 30.f);
        CHECK(!s.Changed() && s.Value().n == 2);
        CHECK(c.u.do_click.send_drag != TRUE);
    }

    // ---- dragging a stop out of the control and releasing there deletes it; dragging out and back keeps it
    {
        Session s;
        const mrd::GradBarLayout l = s.Layout();
        const float y = l.bar_t + 10.f;
        PF_EventExtra c = s.Click(mrd::GradBarX(l, 0.5f), y);  // add one -> 3 stops
        s.Drag(c, mrd::GradBarX(l, 0.5f), y, true);
        CHECK(s.Value().n == 3);
        PF_EventExtra m = s.Click(mrd::GradBarX(l, 0.5f), l.bar_b + 8.f);  // grab its marker
        CHECK(!s.Changed() && s.ctx.plugin_state[1] != 0);
        PF_EventExtra d = s.Drag(m, mrd::GradBarX(l, 0.5f), (float)s.frame_b + 90.f, false);  // away from the control
        CHECK(!s.Changed() && s.Value().n == 3 && s.ctx.plugin_state[2] == 1);  // a preview only, flagged in the context
        d = s.Drag(d, mrd::GradBarX(l, 0.5f), y, false);                        // back in
        CHECK(s.ctx.plugin_state[2] == 0 && s.Value().n == 3);
        d = s.Drag(d, mrd::GradBarX(l, 0.5f), (float)s.frame_t - 80.f, false);
        d = s.Drag(d, mrd::GradBarX(l, 0.5f), (float)s.frame_t - 80.f, true);  // released outside: gone
        CHECK(s.Changed() && s.Value().n == 2 && Valid(s.Value()));
        CHECK(s.ctx.plugin_state[0] == 0);  // nothing selected any more
    }

    // ---- Option-click on a marker deletes it; the last two cannot be deleted
    {
        Session s;
        const mrd::GradBarLayout l = s.Layout();
        PF_EventExtra c = s.Click(mrd::GradBarX(l, 0.5f), l.bar_t + 10.f);
        s.Drag(c, mrd::GradBarX(l, 0.5f), l.bar_t + 10.f, true);
        CHECK(s.Value().n == 3);
        s.Click(mrd::GradBarX(l, 0.5f), l.bar_b + 8.f, 1, PF_Mod_OPT_ALT_KEY);
        CHECK(s.Changed() && s.Value().n == 2);
        s.Click(mrd::GradBarX(l, 1.0f), l.bar_b + 8.f, 1, PF_Mod_OPT_ALT_KEY);
        CHECK(!s.Changed() && s.Value().n == 2);
    }

    // ---- Delete / Backspace remove the selected stop; other keys do nothing
    {
        Session s;
        const mrd::GradBarLayout l = s.Layout();
        PF_EventExtra c = s.Click(mrd::GradBarX(l, 0.4f), l.bar_t + 10.f);
        s.Drag(c, mrd::GradBarX(l, 0.4f), l.bar_t + 10.f, true);
        CHECK(s.Value().n == 3);
        PF_EventExtra k = s.Base(PF_Event_KEYDOWN);
        k.u.key_down.keycode = PF_GENERATE_KEYBOARD_CODE_VALUE_FROM_CHARACTER('A');
        s.defs[kGradIdx].uu.change_flags = 0;
        CHECK(Event(s.desc, s.host, s.params, k) == PF_Err_NONE);
        CHECK(!s.Changed() && s.Value().n == 3);
        k.u.key_down.keycode = PF_GENERATE_KEYBOARD_CODE_VALUE_FROM_CONTROL_CODE(PF_ControlCode_Backspace);
        CHECK(Event(s.desc, s.host, s.params, k) == PF_Err_NONE);
        CHECK(s.Changed() && s.Value().n == 2 && (k.evt_out_flags & PF_EO_HANDLED_EVENT) != 0);
        s.defs[kGradIdx].uu.change_flags = 0;
        CHECK(Event(s.desc, s.host, s.params, k) == PF_Err_NONE);  // nothing selected now
        CHECK(!s.Changed() && s.Value().n == 2);
    }

    // ---- the colour picker is a modal AE dialog: with no app suite a double click selects and changes nothing
    {
        Session s;
        const mrd::GradBarLayout l = s.Layout();
        PF_EventExtra c = s.Click(mrd::GradBarX(l, 0.0f), l.bar_b + 8.f, 2);
        CHECK(!s.Changed() && s.ctx.plugin_state[0] == 1 && c.u.do_click.send_drag != TRUE);  // selected stop 0, no drag follows the dialog
        s.Click(l.sw_l + 4.f, l.sw_t + 4.f);  // the swatch also asks for it
        CHECK(!s.Changed() && s.Value().n == 2);
    }

    // ---- the cursor follows what is under the mouse
    {
        Session s;
        const mrd::GradBarLayout l = s.Layout();
        auto cursor_at = [&](float x, float y, int mods) {
            PF_EventExtra ev = s.Base(PF_Event_ADJUST_CURSOR);
            ev.u.adjust_cursor.screen_point.h = (A_short)x;
            ev.u.adjust_cursor.screen_point.v = (A_short)y;
            ev.u.adjust_cursor.modifiers = mods;
            ev.u.adjust_cursor.set_cursor = PF_Cursor_NONE;
            CHECK(Event(s.desc, s.host, s.params, ev) == PF_Err_NONE);
            return (int)ev.u.adjust_cursor.set_cursor;
        };
        CHECK(cursor_at(mrd::GradBarX(l, 0.5f), l.bar_t + 10.f, 0) == PF_Cursor_PEN_ADD);
        CHECK(cursor_at(mrd::GradBarX(l, 0.0f), l.bar_b + 8.f, 0) == PF_Cursor_FINGER_POINTER);
        CHECK(cursor_at(mrd::GradBarX(l, 0.0f), l.bar_b + 8.f, PF_Mod_OPT_ALT_KEY) == PF_Cursor_PEN_DELETE);
        CHECK(cursor_at(l.sw_l + 4.f, l.sw_t + 4.f, 0) == PF_Cursor_EYEDROPPER);
        CHECK(cursor_at(5.f, 5.f, 0) == PF_Cursor_NONE);  // elsewhere the app decides
    }

    // ---- DRAW without DrawBot (no suites) is handled and harmless; other areas / params are not ours
    {
        Session s;
        PF_EventExtra ev = s.Base(PF_Event_DRAW);
        CHECK(Event(s.desc, s.host, s.params, ev) == PF_Err_NONE);
        CHECK((ev.evt_out_flags & PF_EO_HANDLED_EVENT) != 0);
        PF_EventExtra t = s.Base(PF_Event_DO_CLICK);  // the param's TITLE area
        t.effect_win.area = PF_EA_PARAM_TITLE;
        t.u.do_click.screen_point.h = 150;
        t.u.do_click.screen_point.v = 60;
        CHECK(Event(s.desc, s.host, s.params, t) == PF_Err_NONE);
        CHECK(!s.Changed() && s.Value().n == 2 && (t.evt_out_flags & PF_EO_HANDLED_EVENT) == 0);
        PF_EventExtra o = s.Base(PF_Event_DO_CLICK);  // another param's control
        o.effect_win.index = 1;
        o.u.do_click.screen_point.h = (A_short)s.Layout().bar_l;
        o.u.do_click.screen_point.v = (A_short)(s.Layout().bar_t + 10.f);
        CHECK(Event(s.desc, s.host, s.params, o) == PF_Err_NONE);
        CHECK(!s.Changed() && s.Value().n == 2);
        for (PF_EventType e : {PF_Event_ACTIVATE, PF_Event_DEACTIVATE, PF_Event_IDLE, PF_Event_CLOSE_CONTEXT, PF_Event_MOUSE_EXITED}) {
            PF_EventExtra x = s.Base(e);
            CHECK(Event(s.desc, s.host, s.params, x) == PF_Err_NONE);
        }
        // A broken handle (host gave a block that is too small) draws / clicks as the default set, never faults.
        PF_Handle tiny = HostNew(4);
        s.defs[kGradIdx].u.arb_d.value = tiny;
        PF_EventExtra d = s.Base(PF_Event_DRAW);
        CHECK(Event(s.desc, s.host, s.params, d) == PF_Err_NONE);
        s.Click(s.Layout().bar_l + 50.f, s.Layout().bar_t + 10.f);
        CHECK(!s.Changed());  // the live handle cannot hold a set: not written, not flagged
        s.defs[kGradIdx].u.arb_d.value = s.value;
        HostDispose(tiny);
    }

    // ---- sessions of random events keep the host value valid and never leak or fault
    {
        Session s;
        const mrd::GradBarLayout l = s.Layout();
        unsigned r = 12345u;
        auto rnd = [&r]() {
            r = r * 1664525u + 1013904223u;
            return r >> 8;
        };
        PF_EventExtra last = s.Base(PF_Event_DO_CLICK);
        bool ok = true;
        for (int i = 0; i < 4000; ++i) {
            const float x = l.left - 30.f + (float)(rnd() % 380), y = l.top - 70.f + (float)(rnd() % 230);
            switch (rnd() % 4) {
                case 0: last = s.Click(x, y, 1 + (int)(rnd() % 2), (rnd() % 6) == 0 ? PF_Mod_OPT_ALT_KEY : 0); break;
                case 1: last = s.Drag(last, x, y, false); break;
                case 2: last = s.Drag(last, x, y, true); break;
                default: {
                    PF_EventExtra k = s.Base(PF_Event_KEYDOWN);
                    k.u.key_down.keycode = PF_GENERATE_KEYBOARD_CODE_VALUE_FROM_CONTROL_CODE((rnd() & 1) ? PF_ControlCode_Delete : PF_ControlCode_Backspace);
                    Event(s.desc, s.host, s.params, k);
                }
            }
            ok = ok && Valid(s.Value());
        }
        CHECK(ok);
    }
    CHECK(g_handles.empty());  // every handle the effect made was disposed through the host

    std::printf("%s - %d checks, %d failures\n", g_fails ? "FAILED" : "PASSED", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
