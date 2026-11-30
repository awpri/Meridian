// Generic wipe parity smoke: compiled once per shape via -DMRD_SMOKE_SHAPE
// (1 rect, 2 clock, 3 rings, 4 stripes) with that effect's gendir on the
// include path. Runs the single two-input dispatch and compares against the
// mrd::*WipeRender CPU reference.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "kernels_metal.h"
#include "mrd/transition.h"
#include "mrd_kernel_values.h"
#include "wipe_edge_testset.h"

namespace {

constexpr int W = 30, H = 18;

float Pattern(int x, int y, int c, int which) {
    return (float)((x * (9 + which) + y * 5 + c * 21) % 73) / 72.f;
}

NSUInteger DivUp(NSUInteger a, NSUInteger b) { return (a + b - 1) / b; }

int g_edge_set = 0;  // the wipe edge set under test (wipe_edge_testset.h)

void FillCommon(mrd::WipeCommon& c, float progress, float softness, bool invert) {
    c.progress = progress;
    c.softness = softness;
    c.invert = invert;
    c.e = wipe_edge_test::Set(g_edge_set, (float)W, (float)H);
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

#if MRD_SMOKE_SHAPE == 1
        const char* kKernel = "MrdRectWipe";
#elif MRD_SMOKE_SHAPE == 2
        const char* kKernel = "MrdClockWipe";
#elif MRD_SMOKE_SHAPE == 3
        const char* kKernel = "MrdRingsWipe";
#elif MRD_SMOKE_SHAPE == 4
        const char* kKernel = "MrdStripesWipe";
#elif MRD_SMOKE_SHAPE == 5
        const char* kKernel = "MrdCheckerWipe";
#elif MRD_SMOKE_SHAPE == 6
        const char* kKernel = "MrdDotsWipe";
#elif MRD_SMOKE_SHAPE == 7
        const char* kKernel = "MrdDiffuseWipe";
#elif MRD_SMOKE_SHAPE == 8
        const char* kKernel = "MrdWedgeWipe";
#elif MRD_SMOKE_SHAPE == 9
        const char* kKernel = "MrdStarWipe";
#elif MRD_SMOKE_SHAPE == 10 || MRD_SMOKE_SHAPE == 11
        const char* kKernel = "MrdMultiWedgeWipe";
#elif MRD_SMOKE_SHAPE == 12
        const char* kKernel = "MrdTilesWipe";
#elif MRD_SMOKE_SHAPE == 13
        const char* kKernel = "MrdPointillizeWipe";
#elif MRD_SMOKE_SHAPE == 14
        const char* kKernel = "MrdFbmWipe";
#elif MRD_SMOKE_SHAPE == 15 || MRD_SMOKE_SHAPE == 16
        const char* kKernel = "MrdCellularWipe";
#elif MRD_SMOKE_SHAPE == 17
        const char* kKernel = "MrdWeaveWipe";
#else
        const char* kKernel = "MrdMoireWipe";
#endif
        id<MTLFunction> fn = [lib newFunctionWithName:[NSString stringWithUTF8String:kKernel]];
        NSError* perr = nil;
        id<MTLComputePipelineState> pso =
            fn ? [dev newComputePipelineStateWithFunction:fn error:&perr] : nil;
        if (!pso) {
            std::printf("FAIL: kernel/pipeline missing (%s)\n", kKernel);
            return 1;
        }
        id<MTLCommandQueue> queue = [dev newCommandQueue];
        std::printf("smoke %s: compiled on %s\n", kKernel, [[dev name] UTF8String]);

        std::vector<float> sa((size_t)W * H * 4), sb((size_t)W * H * 4);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                for (int c = 0; c < 4; ++c) {
                    sa[((size_t)y * W + x) * 4 + c] = Pattern(x, y, c, 0);
                    sb[((size_t)y * W + x) * 4 + c] = Pattern(x, y, c, 1);
                }
        std::vector<mrd::PxF> ca((size_t)W * H), cb((size_t)W * H), cd((size_t)W * H);
        for (size_t i = 0; i < ca.size(); ++i) {
            ca[i] = {sa[i * 4 + 3], sa[i * 4 + 2], sa[i * 4 + 1], sa[i * 4 + 0]};
            cb[i] = {sb[i * 4 + 3], sb[i * 4 + 2], sb[i * 4 + 1], sb[i * 4 + 0]};
        }
        const mrd::ConstView<mrd::PxF> va{ca.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))};
        const mrd::ConstView<mrd::PxF> vb{cb.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))};
        const mrd::View<mrd::PxF> vd{cd.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))};

        bool all_ok = true;
        for (g_edge_set = 0; g_edge_set < wipe_edge_test::kSets; ++g_edge_set) {
        // CPU reference + GPU values per shape (frame = W x H, origins 0).
#if MRD_SMOKE_SHAPE == 1
        mrd::RectWipeArgs args;
        FillCommon(args.c, 0.45f, 0.12f, false);
        args.cx = 12.f; args.cy = 8.f;
        args.inv_hx = 1.f / 18.f; args.inv_hy = 1.f / 10.f;
        mrd::RectWipeRender(va, vb, vd, args);
        mrd::MrdRectWipeValues vals;
        vals.cx = args.cx; vals.cy = args.cy; vals.invHx = args.inv_hx; vals.invHy = args.inv_hy;
#elif MRD_SMOKE_SHAPE == 2
        mrd::ClockWipeArgs args;
        FillCommon(args.c, 0.6f, 0.08f, true);
        args.cx = 15.f; args.cy = 9.f; args.start_rad = -1.57079632679f;
        mrd::ClockWipeRender(va, vb, vd, args);
        mrd::MrdClockWipeValues vals;
        vals.cx = args.cx; vals.cy = args.cy; vals.startRad = args.start_rad;
#elif MRD_SMOKE_SHAPE == 3
        mrd::RingsWipeArgs args;
        FillCommon(args.c, 0.5f, 0.1f, false);
        args.cx = 15.f; args.cy = 9.f; args.inv_maxdist = 1.f / 17.5f; args.rings = 4.f;
        mrd::RingsWipeRender(va, vb, vd, args);
        mrd::MrdRingsWipeValues vals;
        vals.cx = args.cx; vals.cy = args.cy; vals.invMaxDist = args.inv_maxdist;
        vals.rings = args.rings;
#elif MRD_SMOKE_SHAPE == 4
        mrd::StripesWipeArgs args;
        FillCommon(args.c, 0.35f, 0.f, false);
        args.dx = 1.f; args.dy = 0.f;
        args.proj_min = 0.f; args.inv_proj_range = 1.f / (float)W; args.stripes = 6.f;
        mrd::StripesWipeRender(va, vb, vd, args);
        mrd::MrdStripesWipeValues vals;
        vals.dirX = args.dx; vals.dirY = args.dy; vals.projMin = args.proj_min;
        vals.invProjRange = args.inv_proj_range; vals.stripes = args.stripes;
#elif MRD_SMOKE_SHAPE == 5
        mrd::CheckerWipeArgs args;
        FillCommon(args.c, 0.4f, 0.1f, false);
        args.cell = 7.f; args.inv_dsx = 1.f; args.inv_dsy = 1.f;
        args.fill = 2;  // exercise Round Bloom
        mrd::CheckerWipeRender(va, vb, vd, args);
        mrd::MrdCheckerWipeValues vals;
        vals.cell = args.cell; vals.invDsx = args.inv_dsx; vals.invDsy = args.inv_dsy;
        vals.fill = args.fill;
#elif MRD_SMOKE_SHAPE == 6
        mrd::DotsWipeArgs args;
        FillCommon(args.c, 0.55f, 0.08f, false);
        args.cell = 6.f; args.inv_dsx = 1.f; args.inv_dsy = 1.f;
        mrd::DotsWipeRender(va, vb, vd, args);
        mrd::MrdDotsWipeValues vals;
        vals.cell = args.cell; vals.invDsx = args.inv_dsx; vals.invDsy = args.inv_dsy;
#elif MRD_SMOKE_SHAPE == 7
        mrd::DiffuseWipeArgs args;
        FillCommon(args.c, 0.5f, 0.f, false);
        args.salt = 991u; args.inv_dsx = 1.f; args.inv_dsy = 1.f;
        mrd::DiffuseWipeRender(va, vb, vd, args);
        mrd::MrdDiffuseWipeValues vals;
        vals.invDsx = args.inv_dsx; vals.invDsy = args.inv_dsy; vals.salt = (int)args.salt;
#elif MRD_SMOKE_SHAPE == 8
        mrd::WedgeWipeArgs args;
        FillCommon(args.c, 0.4f, 0.06f, true);
        args.cx = 15.f; args.cy = 9.f; args.start_rad = -1.57079632679f;
        mrd::WedgeWipeRender(va, vb, vd, args);
        mrd::MrdWedgeWipeValues vals;
        vals.cx = args.cx; vals.cy = args.cy; vals.startRad = args.start_rad;
#elif MRD_SMOKE_SHAPE == 9
        mrd::StarWipeArgs args;
        FillCommon(args.c, 0.5f, 0.1f, false);
        args.cx = 15.f; args.cy = 9.f; args.inv_maxdist = 1.f / 17.5f;
        args.points = 5.f; args.depth = 0.5f; args.rot_rad = -1.57079632679f;
        args.sharp = 2.f;  // exercise the non-neutral spike profile
        mrd::StarWipeRender(va, vb, vd, args);
        mrd::MrdStarWipeValues vals;
        vals.cx = args.cx; vals.cy = args.cy; vals.invMaxDist = args.inv_maxdist;
        vals.points = args.points; vals.depth = args.depth; vals.rotRad = args.rot_rad;
        vals.sharp = args.sharp;
#elif MRD_SMOKE_SHAPE == 10 || MRD_SMOKE_SHAPE == 11
        mrd::MultiWedgeWipeArgs args;
        FillCommon(args.c, 0.45f, 0.07f, false);
        args.cx = 15.f; args.cy = 9.f; args.start_rad = -1.57079632679f;
        args.count = (MRD_SMOKE_SHAPE == 10) ? 2.f : 4.f;
        mrd::MultiWedgeWipeRender(va, vb, vd, args);
        mrd::MrdMultiWedgeWipeValues vals;
        vals.cx = args.cx; vals.cy = args.cy; vals.startRad = args.start_rad;
        vals.count = args.count;
#elif MRD_SMOKE_SHAPE == 12
        mrd::TilesWipeArgs args;
        FillCommon(args.c, 0.5f, 0.05f, false);
        args.cell = 6.f; args.inv_dsx = 1.f; args.inv_dsy = 1.f;
        args.inv_diag = 1.f / 7.f;   // ceil(30/6)+ceil(18/6)-1
        args.fill = 2;               // exercise Round Bloom
        mrd::TilesWipeRender(va, vb, vd, args);
        mrd::MrdTilesWipeValues vals;
        vals.cell = args.cell; vals.invDsx = args.inv_dsx; vals.invDsy = args.inv_dsy;
        vals.invDiag = args.inv_diag; vals.fill = args.fill;
#elif MRD_SMOKE_SHAPE == 13
        mrd::PointillizeWipeArgs args;
        FillCommon(args.c, 0.5f, 0.1f, false);
        args.cell = 5.f; args.inv_dsx = 1.f; args.inv_dsy = 1.f; args.salt = 733u;
        args.anim = 1; args.shape = 3;  // ordered growth with diamond points
        mrd::PointillizeWipeRender(va, vb, vd, args);
        mrd::MrdPointillizeWipeValues vals;
        vals.cell = args.cell; vals.invDsx = args.inv_dsx; vals.invDsy = args.inv_dsy;
        vals.salt = (int)args.salt; vals.anim = args.anim; vals.shape = args.shape;
#elif MRD_SMOKE_SHAPE == 14
        // FBM organic (plasma/cloud/blob/flux share one kernel body); small
        // scale for the tiny frame, distort > 0 so the warp branch is covered.
        mrd::FbmWipeArgs args;
        FillCommon(args.c, 0.5f, 0.1f, false);
        args.scale = 12.f; args.octaves = 3; args.distort = 6.f; args.salt = 4271u;
        args.inv_dsx = 1.f; args.inv_dsy = 1.f;
        mrd::FbmWipeRender(va, vb, vd, args);
        mrd::MrdFbmWipeValues vals;
        vals.scale = args.scale; vals.octaves = args.octaves; vals.distort = args.distort;
        vals.salt = (int)args.salt; vals.invDsx = args.inv_dsx; vals.invDsy = args.inv_dsy;
#elif MRD_SMOKE_SHAPE == 15 || MRD_SMOKE_SHAPE == 16
        // Worley (cellular/bubble share one kernel body; mode differs).
        mrd::CellularWipeArgs args;
        FillCommon(args.c, 0.5f, 0.1f, false);
        args.cell = 8.f; args.salt = 557u;
        args.mode = (MRD_SMOKE_SHAPE == 15) ? 2 : 1;
        args.metric = (MRD_SMOKE_SHAPE == 15) ? 1 : 2;  // bubble side: square cells
        args.inv_dsx = 1.f; args.inv_dsy = 1.f;
        mrd::CellularWipeRender(va, vb, vd, args);
        mrd::MrdCellularWipeValues vals;
        vals.cell = args.cell; vals.salt = (int)args.salt; vals.mode = args.mode;
        vals.metric = args.metric;
        vals.invDsx = args.inv_dsx; vals.invDsy = args.inv_dsy;
#elif MRD_SMOKE_SHAPE == 17
        mrd::WeaveWipeArgs args;
        FillCommon(args.c, 0.45f, 0.08f, false);
        args.band = 5.f; args.inv_dsx = 1.f; args.inv_dsy = 1.f;
        args.cx = W * 0.5f; args.cy = H * 0.5f;
        args.cos_r = std::cos(0.5235987756f);  // 30 degrees — exercise rotation
        args.sin_r = std::sin(0.5235987756f);
        {
            float xmn = 1e9f, xmx = -1e9f, ymn = 1e9f, ymx = -1e9f;
            for (int i = 0; i < 2; ++i)
                for (int j = 0; j < 2; ++j) {
                    const float ox = i ? args.cx : -args.cx, oy = j ? args.cy : -args.cy;
                    const float rx = args.cos_r * ox + args.sin_r * oy;
                    const float ry = args.cos_r * oy - args.sin_r * ox;
                    if (rx < xmn) xmn = rx;
                    if (rx > xmx) xmx = rx;
                    if (ry < ymn) ymn = ry;
                    if (ry > ymx) ymx = ry;
                }
            args.x_min = xmn; args.inv_x_range = 1.f / (xmx - xmn);
            args.y_min = ymn; args.inv_y_range = 1.f / (ymx - ymn);
        }
        mrd::WeaveWipeRender(va, vb, vd, args);
        mrd::MrdWeaveWipeValues vals;
        vals.band = args.band; vals.invDsx = args.inv_dsx; vals.invDsy = args.inv_dsy;
        vals.cosR = args.cos_r; vals.sinR = args.sin_r; vals.cx = args.cx; vals.cy = args.cy;
        vals.xMin = args.x_min; vals.invXRange = args.inv_x_range;
        vals.yMin = args.y_min; vals.invYRange = args.inv_y_range;
#else
        mrd::MoireWipeArgs args;
        FillCommon(args.c, 0.5f, 0.1f, false);
        args.c1x = 13.f; args.c1y = 9.f; args.c2x = 17.f; args.c2y = 9.f;
        args.freq = 3.f; args.inv_maxdist = 1.f / 17.5f;
        mrd::MoireWipeRender(va, vb, vd, args);
        mrd::MrdMoireWipeValues vals;
        vals.c1x = args.c1x; vals.c1y = args.c1y; vals.c2x = args.c2x; vals.c2y = args.c2y;
        vals.freq = args.freq; vals.invMaxDist = args.inv_maxdist;
#endif
        vals.p = {W, W, W, 0, W, H, W, H, W, H, 0, 0, 0, 0, 1,
                  args.c.layer_x0, args.c.layer_y0,
                  args.c.progress, args.c.softness, args.c.invert ? 1 : 0,
                  wipe_edge_test::Values(args.c.e)};

        id<MTLBuffer> b_a = [dev newBufferWithBytes:sa.data()
                                             length:sa.size() * sizeof(float)
                                            options:MTLResourceStorageModeShared];
        id<MTLBuffer> b_b = [dev newBufferWithBytes:sb.data()
                                             length:sb.size() * sizeof(float)
                                            options:MTLResourceStorageModeShared];
        id<MTLBuffer> b_d = [dev newBufferWithLength:(NSUInteger)W * H * 16
                                             options:MTLResourceStorageModeShared];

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
            return 1;
        }

        const float* gpu = (const float*)[b_d contents];
        float max_err = 0.f;
        for (size_t i = 0; i < (size_t)W * H; ++i) {
            const float cpu_ch[4] = {cd[i].blue, cd[i].green, cd[i].red, cd[i].alpha};
            for (int ch = 0; ch < 4; ++ch) {
                const float e = std::fabs(gpu[i * 4 + ch] - cpu_ch[ch]);
                if (e > max_err) max_err = e;
            }
        }
        // atan2/cos shapes diverge slightly between CPU libm and Metal; pixels
        // on a soft matte edge amplify that — still far below visibility.
        const bool kTrigShape = MRD_SMOKE_SHAPE == 2 || MRD_SMOKE_SHAPE == 8 ||
                                (MRD_SMOKE_SHAPE >= 9 && MRD_SMOKE_SHAPE <= 11) ||
                                MRD_SMOKE_SHAPE == 18;
        const float kEps = wipe_edge_test::Eps(g_edge_set, kTrigShape ? 5e-4f : 1e-5f);
        std::printf("  edge set %d: max |gpu-cpu| = %.3g (eps %.0e) %s\n", g_edge_set, max_err, kEps,
                    max_err <= kEps ? "OK" : "FAIL");
        all_ok = all_ok && max_err <= kEps;
        }  // edge sets
        std::printf("%s\n", all_ok ? "PASSED" : "FAILED");
        return all_ok ? 0 : 1;
    }
}
