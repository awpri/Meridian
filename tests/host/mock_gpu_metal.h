// The mock host's GPU world store on Metal (macOS): the same role OpenCL buffers play in the Linux rig, so the
// mock host can drive an effect's REAL Metal path (aegl/src/gpu_metal.mm + the effect's gpu.cpp + its kernels)
// without After Effects. Shared-storage buffers: the CPU reads and writes them in place. Test-only.
#pragma once

#include <cstddef>
#include <string>

namespace mrdhost {
namespace mtl {

// The system's default device and a command queue on it (the queue the effect's dispatches are encoded on).
bool Init(void** device, void** queue, std::string* why);
void Shutdown(void* device, void* queue);
// A zero-filled shared-storage buffer, its CPU pointer, and its release.
void* NewBuffer(void* device, size_t bytes);
void* Contents(void* buffer);
void FreeBuffer(void* buffer);
// Waits for everything submitted to the queue so far (the plug-in's GpuRun commits without waiting, as in AE).
void Sync(void* queue);

}  // namespace mtl
}  // namespace mrdhost
