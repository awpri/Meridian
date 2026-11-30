// smoke_wipe_circle: compiles wipe_circle's exact embedded kernel source on
// the local Metal device and checks GPU-vs-CPU parity for the circle field +
// transition matte.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "kernels_metal.h"  // build-generated for wipe_circle
#include "mrd/transition.h"
#include "mrd_kernel_values.h"
#include "wipe_edge_testset.h"

namespace {

float Pattern(int x, int y, int c, int which) {
    return (float)((x * (5 + which) + y * 17 + c * 23) % 71) / 70.f;
}

NSUInteger DivUp(NSUInteger a, NSUInteger b) { return (a + b - 1) / b; }

bool RunConfig(id<MTLDevice> dev, id<MTLComputePipelineState> pso, id<MTLCommandQueue> queue,
               float progress, float softness, bool invert, int edge_set) {
    const int W = 28, H = 16;

    std::vector<float> sa((size_t)W * H * 4), sb((size_t)W * H * 4);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            for (int c = 0; c < 4; ++c) {
                sa[((size_t)y * W + x) * 4 + c] = Pattern(x, y, c, 0);
                sb[((size_t)y * W + x) * 4 + c] = Pattern(x, y, c, 1);
            }

    auto to_pxf = [&](const std::vector<float>& s, std::vector<mrd::PxF>& out) {
        out.resize((size_t)W * H);
        for (size_t i = 0; i < out.size(); ++i) {
            out[i].blue = s[i * 4 + 0];
            out[i].green = s[i * 4 + 1];
            out[i].red = s[i * 4 + 2];
            out[i].alpha = s[i * 4 + 3];
        }
    };
    std::vector<mrd::PxF> ca, cb, cd((size_t)W * H);
    to_pxf(sa, ca);
    to_pxf(sb, cb);

    mrd::CircleWipeArgs args;
    args.e = wipe_edge_test::Set(edge_set, (float)W, (float)H);
    args.progress = progress;
    args.softness = softness;
    args.invert = invert;
    args.cx = 13.f;
    args.cy = 9.f;
    args.inv_maxdist = 1.f / 16.f;
    mrd::CircleWipeRender(
        mrd::ConstView<mrd::PxF>{ca.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))},
        mrd::ConstView<mrd::PxF>{cb.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))},
        mrd::View<mrd::PxF>{cd.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))}, args);

    id<MTLBuffer> b_a = [dev newBufferWithBytes:sa.data()
                                         length:sa.size() * sizeof(float)
                                        options:MTLResourceStorageModeShared];
    id<MTLBuffer> b_b = [dev newBufferWithBytes:sb.data()
                                         length:sb.size() * sizeof(float)
                                        options:MTLResourceStorageModeShared];
    id<MTLBuffer> b_d = [dev newBufferWithLength:(NSUInteger)W * H * 16
                                         options:MTLResourceStorageModeShared];

    mrd::MrdCircleWipeValues vals = {W, W, W, 0, W, H, W, H, W, H,
                                     0, 0, 0, 0, 1,
                                     args.layer_x0, args.layer_y0, args.cx, args.cy,
                                     args.inv_maxdist, progress, softness, invert ? 1 : 0,
                                     wipe_edge_test::Values(args.e)};

    id<MTLCommandBuffer> cmd = [queue commandBuffer];
    id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];
    MTLSize tpg = MTLSizeMake([pso threadExecutionWidth], 16, 1);
    [enc setComputePipelineState:pso];
    [enc setBuffer:b_a offset:0 atIndex:0];
    [enc setBuffer:b_b offset:0 atIndex:1];
    [enc setBuffer:b_d offset:0 atIndex:2];
    [enc setBytes:&vals length:sizeof(vals) atIndex:3];
    [enc dispatchThreadgroups:MTLSizeMake(DivUp(W, tpg.width), DivUp(H, tpg.height), 1)
        threadsPerThreadgroup:tpg];
    [enc endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    if ([cmd error]) {
        std::printf("FAIL: command buffer error\n");
        return false;
    }

    const float* gpu = (const float*)[b_d contents];
    float max_err = 0.f;
    for (size_t i = 0; i < (size_t)W * H; ++i) {
        const mrd::PxF& c = cd[i];
        const float cpu_ch[4] = {c.blue, c.green, c.red, c.alpha};
        for (int ch = 0; ch < 4; ++ch) {
            const float e = std::fabs(gpu[i * 4 + ch] - cpu_ch[ch]);
            if (e > max_err) max_err = e;
        }
    }
    const float kEps = wipe_edge_test::Eps(edge_set, 1e-5f);
    std::printf("  edge set %d p=%.2f soft=%.2f inv=%d: max |gpu-cpu| = %.3g %s\n", edge_set, progress, softness,
                invert ? 1 : 0, max_err, max_err <= kEps ? "OK" : "FAIL");
    return max_err <= kEps;
}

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
        id<MTLFunction> fn = [lib newFunctionWithName:@"MrdCircleWipe"];
        NSError* perr = nil;
        id<MTLComputePipelineState> pso =
            fn ? [dev newComputePipelineStateWithFunction:fn error:&perr] : nil;
        if (!pso) {
            std::printf("FAIL: kernel/pipeline missing\n");
            return 1;
        }
        id<MTLCommandQueue> queue = [dev newCommandQueue];
        std::printf("smoke_wipe_circle: kernel compiled on %s\n", [[dev name] UTF8String]);

        bool ok = true;
        for (int set = 0; set < wipe_edge_test::kSets; ++set) {
            ok &= RunConfig(dev, pso, queue, 0.45f, 0.15f, false, set);
            ok &= RunConfig(dev, pso, queue, 0.7f, 0.f, true, set);   // hard edge, inverted
        }
        std::printf("%s\n", ok ? "PASSED" : "FAILED");
        return ok ? 0 : 1;
    }
}
