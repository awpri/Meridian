// Linux verification rig: the per-effect test executable supplies its
// effect's OpenCL kernel source (kernels_opencl.h) to the rig's aegl GPU
// backend (tests/host/gpu_opencl.cpp). Test-only.
#pragma once

namespace mrdrig {

// nullptr when the effect has no GPU kernels.
const char* OpenCLSource();

}  // namespace mrdrig
