// T7-08 MRD Stabilize — effect hooks surface (stabilization v1 / v2; TimeOp; Analyze / Reset buttons).
#pragma once
#include "aegl/aegl.h"
#include "mrd/stabilize.h"

namespace fx_stabilize {

const aegl::EffectHooks& Hooks();
const aegl::TimeHooks& Time();
const aegl::AnalysisHooks& Analysis();  // analysis.cpp: the Analyze / Reset buttons, the analysis value, the status line
mrd::StabArgs Decode(const aegl::Recipe& rec);

// Recipe::an_state (set by analysis.cpp's prepare in PreRender):
enum AnalysisState : int {
    kAnLive = 0,     // Motion Source is Live: the original behavior
    kAnActive = 1,   // Analyzed and the analysis serves this frame: an[0..3] = mx, my, A, B (render px), an_bytes[0..7] = its signature
    kAnMissing = 2,  // Analyzed but nothing analyzed yet (or the value is unreadable): Live
    kAnStale = 3,    // Analyzed but Search Range / Accuracy / Subpixel / Motion / layer size / frame rate changed: Live
    kAnRange = 4,    // Analyzed but this frame is outside the analyzed range (or within the smoothing window of an interior end): Live
};

// Shared by the render (Decode) and the analysis glue (analysis.cpp).
int Neighbors(const aegl::Recipe& rec, int* off, int max);                           // Smoothing / Window offsets
mrd::StabArgs Settings(const aegl::Recipe& rec);                                     // everything but the frames
void Weights(const aegl::Recipe& rec, const int* off, int n, mrd::StabArgs* a);     // n and the triangle weights
int GridX(const aegl::Recipe& rec);                                                  // Accuracy -> the SAD grid
int GridY(const aegl::Recipe& rec);
int MotionMode(const aegl::Recipe& rec);                                             // 1 translation, 2 + turn & scale

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_stabilize
