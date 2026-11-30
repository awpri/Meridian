// aegl: the Core ML neural network behind the depth engine's neural backend (mrd/depth_net.h): Depth Anything V2 Small
// (Apache-2.0; Apple's Core ML conversion) loaded from a folder of shared models next to the plug-ins, NOT embedded in
// every bundle. Apple only (aegl/src/depth_coreml.mm); every other platform gets aegl/src/depth_coreml_stub.cpp, which is
// never ready, so the effects fall back to the classical estimator there.
//
//   Where the model is looked for (the first folder that has it wins):
//     $MRD_DEPTH_MODEL_DIR/DepthAnythingV2SmallF16.mlmodelc       (when set: the only place; for tests and odd installs)
//     <the folder that holds this plug-in's .plugin>/Models/DepthAnythingV2SmallF16.mlmodelc
//     ~/Library/Application Support/Meridian/Models/DepthAnythingV2SmallF16.mlmodelc
//   (`xcrun coremlcompiler compile DepthAnythingV2SmallF16.mlpackage <dir>` makes the .mlmodelc; the build does it once,
//   tools/fetch_depth_model.sh does it for a manual install.)
//
//   Threading: After Effects renders frames on many threads, in many Meridian plug-ins at once. There is ONE model per
//   PROCESS — every plug-in that finds an engine already made by another plug-in uses that one (it hangs off the process
//   object through the Objective-C runtime, so no plug-in has a writable global of its own) — loaded on first use,
//   predictions serialized, outputs remembered by the content of the input picture (a frame is predicted once however
//   many windows or effects ask for it, and the result never depends on what was rendered before).
#pragma once

#include <memory>
#include <string>

#include "mrd/depth_net.h"

namespace aegl {

// What can be said about the model without waiting for it.
enum DepthAiState : int {
    kDepthAiUnavailable = 0,  // this build / platform has no Core ML backend
    kDepthAiNotFound = 1,     // no .mlmodelc in any of the folders above
    kDepthAiFound = 2,        // found, not loaded yet
    kDepthAiReady = 3,        // loaded: predictions run
    kDepthAiFailed = 4,       // found but it did not load (see DepthAiDescribe)
};

// A handle to the process-wide network (no state of its own: make one wherever it is needed).
class SharedDepthNet final : public mrd::DepthNet {
public:
    const char* Name() const override;
    bool Ready() const override;  // loads the model on the first call (once; a failure is retried after a pause)
    const char* Status() const override;
    bool Predict(const std::uint8_t* bgra, float* out) const override;
};

// The state of the process-wide model, from a file check (never loads, never blocks on a prediction): what the
// Effect Controls window shows.
DepthAiState DepthAiStateNow();
// The same as an int (EffectDesc::ai_state: aegl.h does not know this header).
inline int DepthAiStateInt() { return (int)DepthAiStateNow(); }
// PreRender (a render thread): load the model if it has not been tried (or its retry pause is over), then the state.
// Used to key AE's cache on whether Estimated (AI) really ran (EffectDesc::ai_ensure). May block for the first load.
int DepthAiEnsureInt();
// One line for the UI / log: why the model is not usable ("" when it is, or has not been needed yet).
const char* DepthAiStatusLine(DepthAiState s);
// A multi-line report: the state, the folders searched, the model path, counters.
std::string DepthAiDescribe();

// A separate engine with its own model from `mlmodelc_path`, its own cache and lock (the process-wide one is untouched):
// the tests compare a direct model run against the plug-in's path, and the stability bench uses it.
std::unique_ptr<mrd::DepthNet> MakeCoreMlDepthNet(const char* mlmodelc_path);

// Counters of an engine since it was made (the process-wide one when `net` is null): predictions run, cache hits, and
// the milliseconds of the last prediction.
struct DepthAiStats {
    unsigned long long predictions = 0, cache_hits = 0;
    double last_ms = 0.0, load_ms = 0.0;
};
DepthAiStats DepthAiStatsOf(const mrd::DepthNet* net);

}  // namespace aegl
