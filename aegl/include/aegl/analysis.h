// aegl: UI-thread helpers for effects with an Analyze button (EffectDesc::analysis; see the AnalysisHooks comment
// in aegl.h for the storage design).
//
// Everything here runs inside PF_Cmd_USER_CHANGED_PARAM (After Effects' UI thread), never in a render.
//
// What the SDK headers (AE 25.6, read on disk) say that this relies on, and what it does not rely on:
//  - PF_Cmd_USER_CHANGED_PARAM "allows you to modify the params array contents to control values or make one
//    control affect others, including arbitrary data", and "You can change as many params as you want at once.
//    These changes are undoable and re-doable by the user" (PF_ChangeFlag_CHANGED_VALUE): the analysis is stored
//    that way (AnalysisStore) and the Motion Source switch rides along as one more changed param.
//  - A layer checked out "in any selector other than PF_Cmd_UPDATE_PARAMS_UI" triggers the real render; in
//    UPDATE_PARAMS_UI it returns black pixels: the analysis walks the frames from the button press only
//    (AnalysisFrame), and the status line never checks a layer out.
//  - PF_UpdateParamUI may change a param's name and PF_PUI_DISABLED from USER_CHANGED_PARAM and UPDATE_PARAMS_UI:
//    the status line is a disabled button whose name is the status text. It is cosmetic: a failure to update it
//    is never returned to the host.
//  - The AEGP PF-interface calls (AEGP_GetEffectLayer, AEGP_ConvertEffectToCompTime, ...) "may only be called
//    during PF_Cmd_FRAME_SETUP, PF_Cmd_RENDER, and PF_Cmd_EVENT::PF_Event_DRAW" (AE_GeneralPlug.h): none is called
//    from here, so the comp's work area is NOT available to an analysis; it covers the layer's own duration
//    (in_data->total_time), see the effect's documentation.
// What a mock host cannot show (how After Effects itself treats the edit of a resized handle, its progress bar,
// undo / redo, save / load) is listed in docs/QA_CHECKLIST.md.
#pragma once

#include "aegl/aegl.h"

namespace aegl {

struct AnalysisUi {
    const EffectDesc* desc = nullptr;
    PF_InData* in_data = nullptr;
    PF_OutData* out_data = nullptr;
    PF_ParamDef** params = nullptr;
    int param_index = 0;  // the button that was pressed (AE index)
    Recipe rec = {};      // the params at the current time, read from params[] (no layer checkouts), + the time fields
};

// The input layer at one time, checked out through the host for as long as this object lives (checked in by the
// destructor on every path, including an early return). `world()` is null when the layer has no pixels there.
class AnalysisFrame {
public:
    AnalysisFrame(AnalysisUi& ui, A_long layer_time);  // checks out the input layer (param 0) at layer time `layer_time`
    ~AnalysisFrame();
    AnalysisFrame(const AnalysisFrame&) = delete;
    AnalysisFrame& operator=(const AnalysisFrame&) = delete;

    PF_Err err() const { return err_; }  // the checkout's: PF_Interrupt_CANCEL when the user cancelled it
    const PF_EffectWorld* world() const { return world_; }
    PF_PixelFormat format() const { return format_; }

private:
    PF_InData* in_data_;
    PF_ParamDef def_;
    PF_EffectWorld* world_ = nullptr;
    PF_PixelFormat format_ = PF_PixelFormat_INVALID;
    PF_Err err_ = PF_Err_NONE;
    bool held_ = false;
};

// Makes these bytes the AnalysisData param's value: the handle in params[] is resized and overwritten (never
// disposed or replaced behind the host's back; a resize that returns another handle is written back) and the
// param is flagged PF_ChangeFlag_CHANGED_VALUE, which is what makes it the (undoable) value every render reads.
// Safe to call with the bytes of the current value. A failed resize leaves the old value untouched.
PF_Err AnalysisStore(AnalysisUi& ui, const unsigned char* bytes, size_t n);

// Sets a popup param (1-based value) as part of this button's action, the way the SDK's Supervisor sample changes
// a param from USER_CHANGED_PARAM; a no-op for anything but a popup.
void AnalysisSetPopup(AnalysisUi& ui, int param_index, int value);

// A progress tick (also the user-abort check). True = the user cancelled: stop and return.
bool AnalysisProgress(AnalysisUi& ui, int done, int total);

// A message box for the user (errors and refusals only; a cancel shows none).
void AnalysisMessage(AnalysisUi& ui, const char* text);

// Rewrites the status line from the param's current value and ui.rec (what the hook's status makes of them).
// Cosmetic: never fails.
void AnalysisRefreshStatus(AnalysisUi& ui);

}  // namespace aegl
