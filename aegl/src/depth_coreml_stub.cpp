// aegl: the depth engine's neural network on platforms without Core ML (Windows, the Linux verification rig): never
// ready, so every effect that offers Estimated (AI) falls back to the classical estimator and says so.
#include "aegl/depth_coreml.h"

namespace aegl {

const char* SharedDepthNet::Name() const { return "Core ML (unavailable)"; }
bool SharedDepthNet::Ready() const { return false; }
const char* SharedDepthNet::Status() const { return "Depth AI is not available on this platform"; }
bool SharedDepthNet::Predict(const std::uint8_t*, float*) const { return false; }

DepthAiState DepthAiStateNow() { return kDepthAiUnavailable; }
int DepthAiEnsureInt() { return (int)kDepthAiUnavailable; }

const char* DepthAiStatusLine(DepthAiState s) {
    switch (s) {
        case kDepthAiUnavailable: return "Depth AI is not available on this platform";
        case kDepthAiNotFound: return "Depth AI model not found";
        case kDepthAiFailed: return "Depth AI model failed to load";
        default: return "";
    }
}

std::string DepthAiDescribe() { return "state: unavailable (no Core ML backend in this build)"; }

std::unique_ptr<mrd::DepthNet> MakeCoreMlDepthNet(const char*) { return nullptr; }

DepthAiStats DepthAiStatsOf(const mrd::DepthNet*) { return DepthAiStats{}; }

}  // namespace aegl
