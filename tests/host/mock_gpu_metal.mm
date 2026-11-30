// See mock_gpu_metal.h. Compiled without ARC (manual retain / release), like aegl/src/gpu_metal.mm.
#include "mock_gpu_metal.h"

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cstring>

namespace mrdhost {
namespace mtl {

bool Init(void** device, void** queue, std::string* why) {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice();  // +1
    if (!dev) {
        *why = "no Metal device";
        return false;
    }
    id<MTLCommandQueue> q = [dev newCommandQueue];  // +1
    if (!q) {
        [dev release];
        *why = "newCommandQueue failed";
        return false;
    }
    *device = (void*)dev;
    *queue = (void*)q;
    return true;
}

void Shutdown(void* device, void* queue) {
    if (queue) [(id<MTLCommandQueue>)queue release];
    if (device) [(id<MTLDevice>)device release];
}

void* NewBuffer(void* device, size_t bytes) {
    id<MTLBuffer> b = [(id<MTLDevice>)device newBufferWithLength:(bytes ? bytes : 16) options:MTLResourceStorageModeShared];
    if (b) std::memset([b contents], 0, [b length]);
    return (void*)b;
}

void* Contents(void* buffer) { return [(id<MTLBuffer>)buffer contents]; }

void FreeBuffer(void* buffer) {
    if (buffer) [(id<MTLBuffer>)buffer release];
}

void Sync(void* queue) {
    @autoreleasepool {
        id<MTLCommandBuffer> cmd = [(id<MTLCommandQueue>)queue commandBuffer];
        [cmd commit];
        [cmd waitUntilCompleted];
    }
}

}  // namespace mtl
}  // namespace mrdhost
