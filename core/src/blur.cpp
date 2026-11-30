#include "mrd/blur.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace mrd {

int BlurSupportRadius(float width, BlurFilter f) {
    if (width <= 1e-3f) return 0;
    float support = (f == BlurFilter::Gauss) ? 1.5f * width : 0.5f * width;
    int r = (int)std::ceil(support);
    return std::min(std::max(r, 0), kMaxRadius);
}

float BlurWeight(int k, float width, BlurFilter f) {
    float ak = (float)std::abs(k);
    switch (f) {
        case BlurFilter::Gauss: {
            float sigma = std::max(width * 0.5f, 1e-3f);
            float t = ak / sigma;
            return std::exp(-0.5f * t * t);
        }
        case BlurFilter::Tri:
            return std::max(0.f, 1.f - ak / (0.5f * width + 1.f));
        case BlurFilter::Box:
        default: {
            float w = 0.5f * width - ak + 1.f;
            return std::min(std::max(w, 0.f), 1.f);
        }
    }
}

namespace {

// One 1D pass over float RGBA. Reads src through (loadFn, edge policy); the
// vertical pass reads the intermediate buffer, which is always fully in range.
struct FloatPlane {
    std::vector<F4> px;
    int w = 0, h = 0;
    F4& at(int x, int y) { return px[(size_t)y * w + x]; }
    const F4& at(int x, int y) const { return px[(size_t)y * w + x]; }
};

template <class P>
F4 SampleEdge(const ConstView<P>& src, int x, int y, EdgeMode edge) {
    if (x < 0 || y < 0 || x >= src.w || y >= src.h) {
        if (edge == EdgeMode::Transparent) return F4{};
        // Repeat and HoldFrame both clamp color AND alpha; Repeat's outward fade
        // comes from the coverage window applied after accumulation, not from
        // the taps themselves (see blur.h).
        x = std::min(std::max(x, 0), src.w - 1);
        y = std::min(std::max(y, 0), src.h - 1);
    }
    return Traits<P>::load(src.at(x, y));
}

// Repeat's per-axis coverage window: 1 inside and on the border, 1 -> 0 across
// the radius outside. cov is the normalized blurred inside-indicator (0..1).
inline float CoverageWindow(float cov) {
    const float w = 2.f * cov;
    return w < 1.f ? w : 1.f;
}

}  // namespace

template <class P>
void BlurRender(const ConstView<P>& src, const View<P>& dst, const BlurArgs& args) {
    const int rx = BlurSupportRadius(args.width_x, args.filter);
    const int ry = BlurSupportRadius(args.width_y, args.filter);

    // Precompute normalized weights per axis (identical formula to the GPU kernel).
    auto make_weights = [&](int r, float width) {
        std::vector<float> w((size_t)r + 1);
        float sum = 0.f;
        for (int k = -r; k <= r; ++k) sum += BlurWeight(k, width, args.filter);
        for (int k = 0; k <= r; ++k) w[(size_t)k] = BlurWeight(k, width, args.filter) / sum;
        return w;
    };
    const std::vector<float> wx = make_weights(rx, args.width_x);
    const std::vector<float> wy = make_weights(ry, args.width_y);

    const bool repeat = (args.edge == EdgeMode::Repeat);
    // Hold Frame holds the layer's own frame; beyond its footprint there IS no
    // frame, so the output is transparent there (NOT a smear of clamped edge
    // taps — 2026-07-21 in-host: Through Blur stretched the incoming layer
    // past its bounds wherever the union rect exceeded it). Standalone blur
    // clips output to the input rect, so this never triggers there.
    const bool hold = (args.edge == EdgeMode::HoldFrame);

    // Horizontal pass into a float intermediate covering dst plus vertical apron.
    FloatPlane inter;
    inter.w = dst.w;
    inter.h = dst.h + 2 * ry;
    inter.px.resize((size_t)inter.w * inter.h);

    for (int iy = 0; iy < inter.h; ++iy) {
        const int sy = iy + args.origin_y - ry;
        for (int x = 0; x < inter.w; ++x) {
            const int sx = x + args.origin_x;
            F4 acc;
            float cov = 0.f;  // normalized (weights sum to 1)
            if (rx == 0) {
                acc = SampleEdge(src, sx, sy, args.edge);
                cov = (sx >= 0 && sx < src.w) ? 1.f : 0.f;
            } else {
                for (int k = -rx; k <= rx; ++k) {
                    const float w = wx[(size_t)std::abs(k)];
                    const F4 s = SampleEdge(src, sx + k, sy, args.edge);
                    acc.r += s.r * w; acc.g += s.g * w; acc.b += s.b * w; acc.a += s.a * w;
                    if (sx + k >= 0 && sx + k < src.w) cov += w;
                }
            }
            if (repeat) acc.a *= CoverageWindow(cov);
            if (hold && (sx < 0 || sx >= src.w)) acc = F4{};
            inter.at(x, iy) = acc;
        }
    }

    // Vertical pass from the intermediate into dst (intermediate is always in
    // range for sampling; coverage tracks the ORIGINAL source rows).
    for (int y = 0; y < dst.h; ++y) {
        for (int x = 0; x < dst.w; ++x) {
            F4 acc;
            float cov = 0.f;
            if (ry == 0) {
                acc = inter.at(x, y);
                const int sy = y + args.origin_y;
                cov = (sy >= 0 && sy < src.h) ? 1.f : 0.f;
            } else {
                for (int k = -ry; k <= ry; ++k) {
                    const float w = wy[(size_t)std::abs(k)];
                    const F4& s = inter.at(x, y + ry + k);
                    acc.r += s.r * w; acc.g += s.g * w; acc.b += s.b * w; acc.a += s.a * w;
                    const int sy = y + args.origin_y + k;
                    if (sy >= 0 && sy < src.h) cov += w;
                }
            }
            if (repeat) acc.a *= CoverageWindow(cov);
            const int syc = y + args.origin_y;
            if (hold && (syc < 0 || syc >= src.h)) acc = F4{};
            dst.at(x, y) = Traits<P>::store(acc);
        }
    }
}

template void BlurRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const BlurArgs&);
template void BlurRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const BlurArgs&);
template void BlurRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const BlurArgs&);

}  // namespace mrd
