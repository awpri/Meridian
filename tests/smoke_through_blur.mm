// Through Blur parity smoke: the full dissolve-through-X GPU chain
// (MrdBlurPass H+V per side, then MrdThroughMix) against the CPU composition
// (mrd::BlurRender x2 + mrd::DissolveRender). Uses distinct X/Y widths and a
// mid-transition mix so every stage contributes.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "kernels_metal.h"
#include "mrd/blur.h"
#include "mrd/transition.h"
#include "mrd_kernel_values.h"

namespace {

constexpr int W = 30, H = 18;
// B is a SMALLER layer placed inside the output (dst(0,0) maps to B(-4,-3)):
// this exercises the Hold Frame footprint rule — beyond B's own bounds the
// blurred B side must be transparent, not a smear of its edge pixels
// (2026-07-21 in-host report on Through Blur).
constexpr int BW = 20, BH = 12, kOffBX = -4, kOffBY = -3;
constexpr float kWx = 2.2f, kWy = 1.7f, kMix = 0.42f;

float Pattern(int x, int y, int c, int which) {
    return (float)((x * (9 + which) + y * 5 + c * 21) % 73) / 72.f;
}

NSUInteger DivUp(NSUInteger a, NSUInteger b) { return (a + b - 1) / b; }

}  // namespace

int main() {
    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (!dev) {
            std::printf("SKIP: no Metal device available\n");
            return 0;
        }
        NSString* source = [NSString
            stringWithFormat:@"#include <metal_stdlib>\nusing namespace metal;\n%s", kMrdMetalSource];
        NSError* err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:source options:nil error:&err];
        if (!lib) {
            std::printf("FAIL: Metal compile: %s\n",
                        err ? [[err localizedDescription] UTF8String] : "(no info)");
            return 1;
        }
        id<MTLComputePipelineState> psoBlur = nil, psoMix = nil;
        {
            NSError* perr = nil;
            id<MTLFunction> f1 = [lib newFunctionWithName:@"MrdBlurPass"];
            id<MTLFunction> f2 = [lib newFunctionWithName:@"MrdThroughMix"];
            psoBlur = f1 ? [dev newComputePipelineStateWithFunction:f1 error:&perr] : nil;
            psoMix = f2 ? [dev newComputePipelineStateWithFunction:f2 error:&perr] : nil;
        }
        if (!psoBlur || !psoMix) {
            std::printf("FAIL: kernel/pipeline missing\n");
            return 1;
        }
        std::printf("smoke MrdThroughBlur chain: compiled on %s\n", [[dev name] UTF8String]);

        const int rx = mrd::BlurSupportRadius(kWx, mrd::BlurFilter::Gauss);
        const int ry = mrd::BlurSupportRadius(kWy, mrd::BlurFilter::Gauss);
        const int interH = H + 2 * ry;

        std::vector<float> sa((size_t)W * H * 4), sb((size_t)BW * BH * 4);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                for (int c = 0; c < 4; ++c)
                    sa[((size_t)y * W + x) * 4 + c] = Pattern(x, y, c, 0);
        for (int y = 0; y < BH; ++y)
            for (int x = 0; x < BW; ++x)
                for (int c = 0; c < 4; ++c)
                    sb[((size_t)y * BW + x) * 4 + c] = Pattern(x, y, c, 1);

        // CPU reference (ARGB structs; BGRA float buffers above are the GPU's).
        std::vector<mrd::PxF> ca((size_t)W * H), cb((size_t)BW * BH);
        for (size_t i = 0; i < ca.size(); ++i)
            ca[i] = {sa[i * 4 + 3], sa[i * 4 + 2], sa[i * 4 + 1], sa[i * 4 + 0]};
        for (size_t i = 0; i < cb.size(); ++i)
            cb[i] = {sb[i * 4 + 3], sb[i * 4 + 2], sb[i * 4 + 1], sb[i * 4 + 0]};
        const mrd::ConstView<mrd::PxF> va{ca.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))};
        const mrd::ConstView<mrd::PxF> vb{cb.data(), BW, BH,
                                          (std::ptrdiff_t)(BW * sizeof(mrd::PxF))};

        mrd::BlurArgs ba;
        ba.width_x = kWx;
        ba.width_y = kWy;
        ba.filter = mrd::BlurFilter::Gauss;
        ba.edge = mrd::EdgeMode::HoldFrame;
        ba.origin_x = 0;
        ba.origin_y = 0;
        std::vector<mrd::PxF> apx((size_t)W * H), bpx((size_t)W * H), cd((size_t)W * H);
        const mrd::View<mrd::PxF> ap{apx.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))};
        const mrd::View<mrd::PxF> bp{bpx.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))};
        const mrd::View<mrd::PxF> vd{cd.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))};
        mrd::BlurRender(va, ap, ba);
        mrd::BlurArgs bb = ba;
        bb.origin_x = kOffBX;
        bb.origin_y = kOffBY;
        mrd::BlurRender(vb, bp, bb);
        // Regression pin: B' outside B's footprint is fully transparent.
        if (bpx[0].alpha != 0.f || bpx[(size_t)(H - 1) * W + (W - 1)].alpha != 0.f ||
            bpx[(size_t)5 * W + 3].alpha != 0.f) {
            std::printf("FAIL: Hold Frame leaked beyond the B footprint\n");
            return 1;
        }
        const mrd::ConstView<mrd::PxF> apc{apx.data(), W, H,
                                           (std::ptrdiff_t)(W * sizeof(mrd::PxF))};
        const mrd::ConstView<mrd::PxF> bpc{bpx.data(), W, H,
                                           (std::ptrdiff_t)(W * sizeof(mrd::PxF))};
        mrd::DissolveArgs dm;
        dm.mix = kMix;
        mrd::DissolveRender(apc, bpc, vd, dm);

        // GPU chain: H+V per side into primes, then the mix.
        mrd::MrdBlurPassValues h;
        h.srcPitch = W;
        h.dstPitch = W;
        h.in16f = 0;
        h.srcW = W;
        h.srcH = H;
        h.dstW = W;
        h.dstH = interH;
        h.offX = 0;
        h.offY = -ry;
        h.horiz = 1;
        h.radius = rx;
        h.filter = (int)mrd::BlurFilter::Gauss;
        h.edge = (int)mrd::EdgeMode::HoldFrame;
        h.width = kWx;
        h.covOff = 0;
        h.covExtent = W;

        mrd::MrdBlurPassValues v = h;
        v.srcH = interH;
        v.dstH = H;
        v.offX = 0;
        v.offY = ry;
        v.horiz = 0;
        v.radius = ry;
        v.width = kWy;
        v.covOff = 0;
        v.covExtent = H;

        // B chain: smaller source at an offset (footprint rule active).
        mrd::MrdBlurPassValues bh = h;
        bh.srcPitch = BW;
        bh.srcW = BW;
        bh.srcH = BH;
        bh.offX = kOffBX;
        bh.offY = kOffBY - ry;
        bh.covOff = kOffBX;
        bh.covExtent = BW;

        mrd::MrdBlurPassValues bv = v;
        bv.covOff = kOffBY;
        bv.covExtent = BH;

        mrd::MrdDissolveValues m;
        m.aPitch = W;
        m.bPitch = W;
        m.dstPitch = W;
        m.in16f = 0;
        m.dstW = W;
        m.dstH = H;
        m.aW = W;
        m.aH = H;
        m.bW = W;
        m.bH = H;
        m.offAX = 0;
        m.offAY = 0;
        m.offBX = 0;
        m.offBY = 0;
        m.hasB = 1;
        m.mix = kMix;

        id<MTLBuffer> bufA = [dev newBufferWithBytes:sa.data()
                                              length:sa.size() * sizeof(float)
                                             options:MTLResourceStorageModeShared];
        id<MTLBuffer> bufB = [dev newBufferWithBytes:sb.data()
                                              length:sb.size() * sizeof(float)
                                             options:MTLResourceStorageModeShared];
        id<MTLBuffer> interA = [dev newBufferWithLength:(NSUInteger)W * interH * 16
                                                options:MTLResourceStorageModeShared];
        id<MTLBuffer> interB = [dev newBufferWithLength:(NSUInteger)W * interH * 16
                                                options:MTLResourceStorageModeShared];
        id<MTLBuffer> aPrime = [dev newBufferWithLength:(NSUInteger)W * H * 16
                                                options:MTLResourceStorageModeShared];
        id<MTLBuffer> bPrime = [dev newBufferWithLength:(NSUInteger)W * H * 16
                                                options:MTLResourceStorageModeShared];
        id<MTLBuffer> bufD = [dev newBufferWithLength:(NSUInteger)W * H * 16
                                              options:MTLResourceStorageModeShared];

        id<MTLCommandQueue> queue = [dev newCommandQueue];
        id<MTLCommandBuffer> cmd = [queue commandBuffer];
        id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];
        MTLSize tpg = MTLSizeMake([psoBlur threadExecutionWidth], 16, 1);

        struct Step {
            id<MTLComputePipelineState> pso;
            id<MTLBuffer> in, out;
            const void* vals;
            size_t size;
            int gw, gh;
        } steps[5] = {
            {psoBlur, bufA, interA, &h, sizeof(h), W, interH},
            {psoBlur, interA, aPrime, &v, sizeof(v), W, H},
            {psoBlur, bufB, interB, &bh, sizeof(bh), W, interH},
            {psoBlur, interB, bPrime, &bv, sizeof(bv), W, H},
            {psoMix, aPrime, bPrime, &m, sizeof(m), W, H},
        };
        for (int i = 0; i < 5; ++i) {
            [enc setComputePipelineState:steps[i].pso];
            if (steps[i].pso == psoMix) {
                [enc setBuffer:steps[i].in offset:0 atIndex:0];
                [enc setBuffer:steps[i].out offset:0 atIndex:1];
                [enc setBuffer:bufD offset:0 atIndex:2];
                [enc setBytes:steps[i].vals length:steps[i].size atIndex:3];
            } else {
                [enc setBuffer:steps[i].in offset:0 atIndex:0];
                [enc setBuffer:steps[i].out offset:0 atIndex:1];
                [enc setBytes:steps[i].vals length:steps[i].size atIndex:2];
            }
            [enc dispatchThreadgroups:MTLSizeMake(DivUp((NSUInteger)steps[i].gw, tpg.width),
                                                  DivUp((NSUInteger)steps[i].gh, tpg.height), 1)
                threadsPerThreadgroup:tpg];
        }
        [enc endEncoding];
        [cmd commit];
        [cmd waitUntilCompleted];
        if ([cmd error]) {
            std::printf("FAIL: command buffer error\n");
            return 1;
        }

        const float* gpu = (const float*)[bufD contents];
        float max_err = 0.f;
        for (size_t i = 0; i < (size_t)W * H; ++i) {
            const float cpu_ch[4] = {cd[i].blue, cd[i].green, cd[i].red, cd[i].alpha};
            for (int ch = 0; ch < 4; ++ch) {
                const float e = std::fabs(gpu[i * 4 + ch] - cpu_ch[ch]);
                if (e > max_err) max_err = e;
            }
        }
        const float kEps = 1e-5f;
        std::printf("  wx=%.2f wy=%.2f mix=%.2f: max |gpu-cpu| = %.3g (eps %.0e) %s\n", kWx,
                    kWy, kMix, max_err, kEps, max_err <= kEps ? "OK" : "FAIL");
        std::printf("%s\n", max_err <= kEps ? "PASSED" : "FAILED");
        return max_err <= kEps ? 0 : 1;
    }
}
