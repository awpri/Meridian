// Through Glow parity smoke: the full dissolve-through-X GPU chain
// (MrdGlowExtract -> MrdBlurPass H/V -> MrdGlowComp per side, then
// MrdThroughMix) against the CPU composition (mrd::GlowRender x2 +
// mrd::DissolveRender), at a mid-transition intensity.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "kernels_metal.h"
#include "mrd/blur.h"
#include "mrd/glow.h"
#include "mrd/transition.h"
#include "mrd_kernel_values.h"

namespace {

constexpr int W = 30, H = 18;
constexpr float kWx = 2.4f, kWy = 1.9f, kMix = 0.42f;
constexpr float kThreshold = 0.35f, kIntensity = 1.2f;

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
        id<MTLComputePipelineState> psoExtract = nil, psoBlur = nil, psoComp = nil,
                                    psoMix = nil;
        {
            NSError* perr = nil;
            id<MTLFunction> f;
            f = [lib newFunctionWithName:@"MrdGlowExtract"];
            psoExtract = f ? [dev newComputePipelineStateWithFunction:f error:&perr] : nil;
            f = [lib newFunctionWithName:@"MrdBlurPass"];
            psoBlur = f ? [dev newComputePipelineStateWithFunction:f error:&perr] : nil;
            f = [lib newFunctionWithName:@"MrdGlowComp"];
            psoComp = f ? [dev newComputePipelineStateWithFunction:f error:&perr] : nil;
            f = [lib newFunctionWithName:@"MrdThroughMix"];
            psoMix = f ? [dev newComputePipelineStateWithFunction:f error:&perr] : nil;
        }
        if (!psoExtract || !psoBlur || !psoComp || !psoMix) {
            std::printf("FAIL: kernel/pipeline missing\n");
            return 1;
        }
        std::printf("smoke MrdThroughGlow chain: compiled on %s\n", [[dev name] UTF8String]);

        const int rx = mrd::BlurSupportRadius(kWx, mrd::BlurFilter::Gauss);
        const int ry = mrd::BlurSupportRadius(kWy, mrd::BlurFilter::Gauss);
        const int interH = H + 2 * ry;
        (void)rx;

        std::vector<float> sa((size_t)W * H * 4), sb((size_t)W * H * 4);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                for (int c = 0; c < 4; ++c) {
                    sa[((size_t)y * W + x) * 4 + c] = Pattern(x, y, c, 0);
                    sb[((size_t)y * W + x) * 4 + c] = Pattern(x, y, c, 1);
                }

        // CPU reference.
        std::vector<mrd::PxF> ca((size_t)W * H), cb((size_t)W * H);
        for (size_t i = 0; i < ca.size(); ++i) {
            ca[i] = {sa[i * 4 + 3], sa[i * 4 + 2], sa[i * 4 + 1], sa[i * 4 + 0]};
            cb[i] = {sb[i * 4 + 3], sb[i * 4 + 2], sb[i * 4 + 1], sb[i * 4 + 0]};
        }
        const mrd::ConstView<mrd::PxF> va{ca.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))};
        const mrd::ConstView<mrd::PxF> vb{cb.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))};

        mrd::GlowArgs ga;
        ga.threshold = kThreshold;
        ga.width_x = kWx;
        ga.width_y = kWy;
        ga.intensity = kIntensity;
        ga.mode = mrd::GlowMode::Add;
        ga.origin_x = 0;
        ga.origin_y = 0;
        std::vector<mrd::PxF> apx((size_t)W * H), bpx((size_t)W * H), cd((size_t)W * H);
        const mrd::View<mrd::PxF> ap{apx.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))};
        const mrd::View<mrd::PxF> bp{bpx.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))};
        const mrd::View<mrd::PxF> vd{cd.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))};
        mrd::GlowRender(va, ap, ga);
        mrd::GlowRender(vb, bp, ga);
        const mrd::ConstView<mrd::PxF> apc{apx.data(), W, H,
                                           (std::ptrdiff_t)(W * sizeof(mrd::PxF))};
        const mrd::ConstView<mrd::PxF> bpc{bpx.data(), W, H,
                                           (std::ptrdiff_t)(W * sizeof(mrd::PxF))};
        mrd::DissolveArgs dm;
        dm.mix = kMix;
        mrd::DissolveRender(apc, bpc, vd, dm);

        // GPU values (origins 0, dst = src size).
        mrd::MrdGlowExtractValues e;
        e.srcPitch = W;
        e.dstPitch = W;
        e.in16f = 0;
        e.w = W;
        e.h = H;
        e.threshold = kThreshold;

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
        h.edge = (int)mrd::EdgeMode::Transparent;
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

        mrd::MrdGlowCompValues c;
        c.srcPitch = W;
        c.glowPitch = W;
        c.dstPitch = W;
        c.in16f = 0;
        c.dstW = W;
        c.dstH = H;
        c.offX = 0;
        c.offY = 0;
        c.srcW = W;
        c.srcH = H;
        c.intensity = kIntensity;
        c.mode = 1;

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
        auto mk = [&](int w2, int h2) {
            return [dev newBufferWithLength:(NSUInteger)w2 * h2 * 16
                                    options:MTLResourceStorageModeShared];
        };
        id<MTLBuffer> hiA = mk(W, H), interA = mk(W, interH), glowA = mk(W, H),
                      aPrime = mk(W, H);
        id<MTLBuffer> hiB = mk(W, H), interB = mk(W, interH), glowB = mk(W, H),
                      bPrime = mk(W, H);
        id<MTLBuffer> bufD = mk(W, H);

        id<MTLCommandQueue> queue = [dev newCommandQueue];
        id<MTLCommandBuffer> cmd = [queue commandBuffer];
        id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];
        MTLSize tpg = MTLSizeMake([psoBlur threadExecutionWidth], 16, 1);

        struct Step {
            id<MTLComputePipelineState> pso;
            id<MTLBuffer> b0, b1, b2;  // b2 = nil for 2-buffer kernels
            const void* vals;
            size_t size;
            int gw, gh;
        } steps[9] = {
            {psoExtract, bufA, hiA, nil, &e, sizeof(e), W, H},
            {psoBlur, hiA, interA, nil, &h, sizeof(h), W, interH},
            {psoBlur, interA, glowA, nil, &v, sizeof(v), W, H},
            {psoComp, bufA, glowA, aPrime, &c, sizeof(c), W, H},
            {psoExtract, bufB, hiB, nil, &e, sizeof(e), W, H},
            {psoBlur, hiB, interB, nil, &h, sizeof(h), W, interH},
            {psoBlur, interB, glowB, nil, &v, sizeof(v), W, H},
            {psoComp, bufB, glowB, bPrime, &c, sizeof(c), W, H},
            {psoMix, aPrime, bPrime, bufD, &m, sizeof(m), W, H},
        };
        for (int i = 0; i < 9; ++i) {
            [enc setComputePipelineState:steps[i].pso];
            [enc setBuffer:steps[i].b0 offset:0 atIndex:0];
            [enc setBuffer:steps[i].b1 offset:0 atIndex:1];
            int vi = 2;
            if (steps[i].b2) {
                [enc setBuffer:steps[i].b2 offset:0 atIndex:2];
                vi = 3;
            }
            [enc setBytes:steps[i].vals length:steps[i].size atIndex:(NSUInteger)vi];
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
                const float ec = std::fabs(gpu[i * 4 + ch] - cpu_ch[ch]);
                if (ec > max_err) max_err = ec;
            }
        }
        const float kEps = 1e-5f;
        std::printf("  thr=%.2f int=%.2f mix=%.2f: max |gpu-cpu| = %.3g (eps %.0e) %s\n",
                    kThreshold, kIntensity, kMix, max_err, kEps,
                    max_err <= kEps ? "OK" : "FAIL");
        std::printf("%s\n", max_err <= kEps ? "PASSED" : "FAILED");
        return max_err <= kEps ? 0 : 1;
    }
}
