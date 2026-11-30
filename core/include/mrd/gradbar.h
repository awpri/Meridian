// mrd_core: the interaction model of the gradient-stops editor (the custom
// Effect Controls control of MRD Gradient Stops) — geometry, hit testing and
// what a click / drag / key does to a stop set. No AE headers, no drawing: the
// aegl glue (aegl/src/stops_ui.cpp) translates host events into these calls and
// paints with DrawBot, and mrdtest drives the same functions headlessly, so
// everything about the editing behaviour except the host wiring is tested.
//
// Control layout (window px, y down), inside the host-given frame:
//   - the gradient bar (24 px) with a 12 px margin each side;
//   - below it the marker strip: one pentagon marker per stop, its tip on the
//     bar at the stop's position;
//   - below that a colour swatch of the selected stop and a text label (72 px control).
//
// Behaviour:
//   click a marker            select it, start dragging it (double click: pick its colour)
//   Option/Alt-click a marker delete it
//   click the bar / the strip add a stop there (colour = the gradient at that point), select, drag it
//   drag                      moves the stop; it re-sorts past its neighbours (the
//                             selection follows); moving off the control vertically
//                             and releasing there deletes it (drag-out)
//   Delete / Backspace        delete the selected stop
//   click the swatch          pick the selected stop's colour
//   Never fewer than two stops, never more than 16.
#pragma once
#include "mrd/gradstops.h"

namespace mrd {

inline constexpr float kGradBarMarginX = 12.f;
inline constexpr float kGradBarHeight = 24.f;
inline constexpr float kGradMarkerHalfWidth = 6.f;
inline constexpr float kGradMarkerHeight = 14.f;
inline constexpr float kGradDragOutPx = 28.f;  // vertical distance off the control that counts as "dragged out"

struct GradBarLayout {
    float left, top, right, bottom;  // the host-given frame
    float bar_l, bar_r, bar_t, bar_b;
    float mark_b;                    // bottom of the marker strip
    float sw_l, sw_r, sw_t, sw_b;    // swatch of the selected stop
    float text_x, text_y;            // label origin (top left)
};

GradBarLayout GradBarLayoutFor(float left, float top, float right, float bottom);
float GradBarX(const GradBarLayout& l, float pos);  // a stop position -> window x
float GradBarPos(const GradBarLayout& l, float x);  // window x -> position, clamped to 0..1

enum GradHitKind : int { kGradHitNone = 0, kGradHitMarker, kGradHitBar, kGradHitSwatch };
struct GradHit {
    int kind;
    int index;  // the marker's stop index (kGradHitMarker), else -1
};
// The marker nearest the point wins (ties: the later, i.e. the one drawn on top).
GradHit GradBarHitTest(const GradStops& g, const GradBarLayout& l, float x, float y);

// Transient editor state: lives in the host's Effect Controls context, never
// in the param (selecting must not create an undo step or a keyframe).
struct GradEdit {
    int selected;   // stop index, -1 none
    int dragging;   // the stop under the mouse button, -1 none
    int drag_out;   // 1 while the pointer is off the control (release deletes)
};
inline GradEdit GradEditNone() { return GradEdit{-1, -1, 0}; }

// What an event did (bit flags).
enum GradEditResult : int {
    kGradEditNothing = 0,
    kGradEditChanged = 1,  // the stop set changed (a new value for the host: undo step, re-render)
    kGradEditRedraw = 2,   // only the editor's own look changed (selection, drag preview)
    kGradEditPickColor = 4 // open the colour picker for edit.selected
};

int GradBarMouseDown(GradStops& g, const GradBarLayout& l, GradEdit& e, float x, float y, int num_clicks,
                     bool alt_delete);
// A drag event; `last` = the button went up. Resets e.dragging / e.drag_out on the last one.
int GradBarMouseDrag(GradStops& g, const GradBarLayout& l, GradEdit& e, float x, float y, bool last);
int GradBarDeleteKey(GradStops& g, GradEdit& e);
// The user picked a colour for the selected stop (alpha is kept).
int GradBarApplyColor(GradStops& g, const GradEdit& e, float r, float gg, float b);
// Keeps a selection valid after the data changed under it (undo, keyframe at another time).
void GradEditClamp(const GradStops& g, GradEdit& e);

}  // namespace mrd
