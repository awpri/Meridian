// mrd_core: host-agnostic image views and pixel depth traits (INF-02).
// No AE headers here — the aegl layer maps PF_EffectWorld onto these views.
#pragma once
#include <cstddef>
#include <cstdint>

namespace mrd {

// Canonical working color: straight RGBA float. 32bpc values may exceed [0,1]
// and go negative (HDR); traits clamp only when storing to 8/16-bit.
struct F4 {
    float r = 0.f, g = 0.f, b = 0.f, a = 0.f;
};

// Channel layouts mirror After Effects' CPU pixel structs (ARGB order):
//   PF_Pixel      { A_u_char  alpha, red, green, blue }   white = 255
//   PF_Pixel16    { A_u_short alpha, red, green, blue }   white = 32768 (not 65535)
//   PF_PixelFloat { PF_FpShort alpha, red, green, blue }  white = 1.0, unclamped
// aegl/render_cpu.cpp static_asserts these layouts against the real SDK structs.
struct Px8  { uint8_t  alpha, red, green, blue; };
struct Px16 { uint16_t alpha, red, green, blue; };
struct PxF  { float    alpha, red, green, blue; };

template <class P> struct Traits;

template <> struct Traits<Px8> {
    static constexpr float kWhite = 255.f;
    static F4 load(const Px8& p) {
        constexpr float s = 1.f / 255.f;
        return {p.red * s, p.green * s, p.blue * s, p.alpha * s};
    }
    static Px8 store(const F4& c) {
        return {q(c.a), q(c.r), q(c.g), q(c.b)};
    }
private:
    static uint8_t q(float v) {
        v = v * 255.f + 0.5f;
        if (v <= 0.f) return 0;
        if (v >= 255.f) return 255;
        return (uint8_t)v;
    }
};

template <> struct Traits<Px16> {
    static constexpr float kWhite = 32768.f;
    static F4 load(const Px16& p) {
        constexpr float s = 1.f / 32768.f;
        return {p.red * s, p.green * s, p.blue * s, p.alpha * s};
    }
    static Px16 store(const F4& c) {
        return {q(c.a), q(c.r), q(c.g), q(c.b)};
    }
private:
    static uint16_t q(float v) {
        v = v * 32768.f + 0.5f;
        if (v <= 0.f) return 0;
        if (v >= 32768.f) return 32768;
        return (uint16_t)v;
    }
};

template <> struct Traits<PxF> {
    static constexpr float kWhite = 1.f;
    static F4 load(const PxF& p) { return {p.red, p.green, p.blue, p.alpha}; }
    static PxF store(const F4& c) { return {c.a, c.r, c.g, c.b}; }  // no clamp: HDR-safe
};

// Non-owning, row-pitched view. rowbytes is in BYTES (AE worlds are padded).
template <class P>
struct View {
    P* base = nullptr;
    int w = 0, h = 0;
    std::ptrdiff_t rowbytes = 0;

    P* row(int y) const {
        return reinterpret_cast<P*>(reinterpret_cast<char*>(base) + y * rowbytes);
    }
    // View is a non-owning handle (span semantics): a const View still
    // designates mutable pixels.
    P& at(int x, int y) const { return row(y)[x]; }
};

template <class P>
struct ConstView {
    const P* base = nullptr;
    int w = 0, h = 0;
    std::ptrdiff_t rowbytes = 0;

    const P* row(int y) const {
        return reinterpret_cast<const P*>(reinterpret_cast<const char*>(base) + y * rowbytes);
    }
    const P& at(int x, int y) const { return row(y)[x]; }
};

}  // namespace mrd
