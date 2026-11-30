// mrd_core: the gradient-stops editor's interaction model (see mrd/gradbar.h).
#include "mrd/gradbar.h"

#include <cmath>

namespace mrd {

GradBarLayout GradBarLayoutFor(float left, float top, float right, float bottom) {
    GradBarLayout l;
    l.left = left;
    l.top = top;
    l.right = right;
    l.bottom = bottom;
    l.bar_l = left + kGradBarMarginX;
    l.bar_r = right - kGradBarMarginX;
    if (l.bar_r - l.bar_l < 24.f) l.bar_r = l.bar_l + 24.f;  // a sliver of a window still has a bar
    l.bar_t = top + 6.f;
    l.bar_b = l.bar_t + kGradBarHeight;
    l.mark_b = l.bar_b + kGradMarkerHeight + 1.f;
    l.sw_l = l.bar_l;
    l.sw_r = l.bar_l + 30.f;
    l.sw_t = top + 50.f;
    l.sw_b = l.sw_t + 12.f;
    l.text_x = l.sw_r + 8.f;
    // DrawBot does not document whether DrawString's origin is the top or the baseline of the
    // text: 4 px below the swatch's top keeps an 11-13 px label clear of the marker strip
    // (above) and inside the 72 px control (below) under either reading.
    l.text_y = top + 54.f;
    return l;
}

float GradBarX(const GradBarLayout& l, float pos) {
    const float p = pos < 0.f ? 0.f : (pos > 1.f ? 1.f : pos);
    return l.bar_l + (l.bar_r - l.bar_l) * p;
}

float GradBarPos(const GradBarLayout& l, float x) {
    const float w = l.bar_r - l.bar_l;
    if (!(w > 0.f)) return 0.f;
    const float p = (x - l.bar_l) / w;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

GradHit GradBarHitTest(const GradStops& g, const GradBarLayout& l, float x, float y) {
    GradHit h{kGradHitNone, -1};
    // Swatch first (it sits below the marker strip, so no overlap).
    if (x >= l.sw_l && x <= l.sw_r && y >= l.sw_t && y <= l.sw_b) return GradHit{kGradHitSwatch, -1};
    // Markers hang from the bar's lower edge.
    if (y >= l.bar_b - 4.f && y <= l.mark_b + 3.f) {
        float best = kGradMarkerHalfWidth + 2.f;
        for (int i = 0; i < g.n && i < kMaxGradStops; ++i) {
            const float d = std::fabs(x - GradBarX(l, g.s[i].pos));
            if (d <= best) {  // <=: of equally close markers the later one (drawn on top) wins
                best = d;
                h = GradHit{kGradHitMarker, i};
            }
        }
        if (h.kind == kGradHitMarker) return h;
    }
    // The bar and the empty marker strip add a stop (a little slack at both ends).
    if (x >= l.bar_l - 6.f && x <= l.bar_r + 6.f && y >= l.bar_t && y <= l.mark_b + 3.f) {
        return GradHit{kGradHitBar, -1};
    }
    return h;
}

namespace {

int NearestStop(const GradStops& g, const GradBarLayout& l, float x) {
    int best = 0;
    float bd = 1e30f;
    for (int i = 0; i < g.n; ++i) {
        const float d = std::fabs(x - GradBarX(l, g.s[i].pos));
        if (d <= bd) {
            bd = d;
            best = i;
        }
    }
    return best;
}

}  // namespace

int GradBarMouseDown(GradStops& g, const GradBarLayout& l, GradEdit& e, float x, float y, int num_clicks,
                     bool alt_delete) {
    e.dragging = -1;
    e.drag_out = 0;
    const GradHit h = GradBarHitTest(g, l, x, y);
    if (h.kind == kGradHitMarker) {
        if (alt_delete) {
            if (!GradRemoveStop(g, h.index)) {
                e.selected = h.index;  // cannot delete the last two: just select it
                return kGradEditRedraw;
            }
            e.selected = -1;
            return kGradEditChanged | kGradEditRedraw;
        }
        e.selected = h.index;
        e.dragging = h.index;
        return kGradEditRedraw | (num_clicks >= 2 ? kGradEditPickColor : 0);
    }
    if (h.kind == kGradHitBar) {
        if (g.n >= kMaxGradStops) {  // full: select the nearest instead of adding
            e.selected = NearestStop(g, l, x);
            e.dragging = e.selected;
            return kGradEditRedraw;
        }
        const int at = GradAddStop(g, GradBarPos(l, x));
        if (at < 0) return kGradEditNothing;
        e.selected = at;
        e.dragging = at;
        return kGradEditChanged | kGradEditRedraw;
    }
    if (h.kind == kGradHitSwatch) {
        return e.selected >= 0 && e.selected < g.n ? kGradEditPickColor : kGradEditNothing;
    }
    return kGradEditNothing;
}

int GradBarMouseDrag(GradStops& g, const GradBarLayout& l, GradEdit& e, float x, float y, bool last) {
    int result = kGradEditNothing;
    if (e.dragging >= 0 && e.dragging < g.n) {
        const bool out = y < l.top - kGradDragOutPx || y > l.bottom + kGradDragOutPx;
        if (out) {
            if (!e.drag_out) result |= kGradEditRedraw;
            e.drag_out = 1;  // the stop stays where it was; releasing here deletes it
        } else {
            if (e.drag_out) result |= kGradEditRedraw;
            e.drag_out = 0;
            const float pos = GradBarPos(l, x);
            if (pos != g.s[e.dragging].pos) {
                const int at = GradMoveStop(g, e.dragging, pos);
                if (at >= 0) {
                    e.dragging = at;
                    e.selected = at;
                    result |= kGradEditChanged | kGradEditRedraw;
                }
            }
        }
        if (last && e.drag_out) {
            if (GradRemoveStop(g, e.dragging)) {
                e.selected = -1;
                result |= kGradEditChanged | kGradEditRedraw;
            } else {
                result |= kGradEditRedraw;  // nothing to delete at two stops: it just snaps back
            }
        }
    }
    if (last) {
        e.dragging = -1;
        e.drag_out = 0;
        result |= kGradEditRedraw;
    }
    return result;
}

int GradBarDeleteKey(GradStops& g, GradEdit& e) {
    if (e.selected < 0 || e.selected >= g.n) return kGradEditNothing;
    if (!GradRemoveStop(g, e.selected)) return kGradEditNothing;
    e.selected = -1;
    e.dragging = -1;
    e.drag_out = 0;
    return kGradEditChanged | kGradEditRedraw;
}

int GradBarApplyColor(GradStops& g, const GradEdit& e, float r, float gg, float b) {
    if (e.selected < 0 || e.selected >= g.n) return kGradEditNothing;
    GradSetColor(g, e.selected, r, gg, b, g.s[e.selected].a);
    return kGradEditChanged | kGradEditRedraw;
}

void GradEditClamp(const GradStops& g, GradEdit& e) {
    if (e.selected >= g.n) e.selected = -1;
    if (e.dragging >= g.n) {
        e.dragging = -1;
        e.drag_out = 0;
    }
    if (e.selected < -1) e.selected = -1;
}

}  // namespace mrd
