// Probe of the Core ML Depth Anything V2 Small package (models/DepthAnythingV2SmallF16.mlpackage) for the depth
// engine's next backend (docs/DEPTH_ENGINE.md section 5). Not part of any build: it runs the model once on a
// raw 8-bit RGBA image, times 30 predictions, and writes the depth image as float32 so a test harness can score it.
//
//   xcrun coremlcompiler compile models/DepthAnythingV2SmallF16.mlpackage /tmp/coreml
//   xcrun swiftc -O tools/coreml_depth_probe.swift -o /tmp/coreml/probe
//   /tmp/coreml/probe /tmp/coreml/DepthAnythingV2SmallF16.mlmodelc frame.rgba 480 270 depth.f32
//
// The model (measured with this tool): input "image" 518 x 392 BGRA8 (kCVPixelFormatType_32BGRA); output "depth"
// 518 x 392 OneComponent16Half (relative inverse depth, larger = nearer, min-max normalized per image: the
// scale and shift float from frame to frame). The image is bilinearly resized to the model's input (stretched, as
// Apple's sample does) and the output back to the image's size.
import CoreML
import CoreVideo
import Foundation

let args = CommandLine.arguments
guard args.count == 6, let W = Int(args[3]), let H = Int(args[4]) else {
    print("usage: probe <model.mlmodelc> <rgba.raw> <width> <height> <out.f32>")
    exit(2)
}
let MW = 518, MH = 392
let model = try MLModel(contentsOf: URL(fileURLWithPath: args[1]))
let raw = try Data(contentsOf: URL(fileURLWithPath: args[2]))
precondition(raw.count == W * H * 4, "raw RGBA size does not match width x height")

var pb: CVPixelBuffer?
CVPixelBufferCreate(nil, MW, MH, kCVPixelFormatType_32BGRA, [kCVPixelBufferIOSurfacePropertiesKey as String: [:]] as CFDictionary, &pb)
CVPixelBufferLockBaseAddress(pb!, [])
let base = CVPixelBufferGetBaseAddress(pb!)!.assumingMemoryBound(to: UInt8.self)
let rb = CVPixelBufferGetBytesPerRow(pb!)
raw.withUnsafeBytes { (p: UnsafeRawBufferPointer) in
    let s = p.bindMemory(to: UInt8.self)
    for y in 0..<MH {
        for x in 0..<MW {
            let fx = (Float(x) + 0.5) * Float(W) / Float(MW) - 0.5, fy = (Float(y) + 0.5) * Float(H) / Float(MH) - 0.5
            let x0 = max(0, min(W - 1, Int(floor(fx)))), y0 = max(0, min(H - 1, Int(floor(fy))))
            let x1 = min(W - 1, x0 + 1), y1 = min(H - 1, y0 + 1)
            let tx = max(0, min(1, fx - Float(x0))), ty = max(0, min(1, fy - Float(y0)))
            for k in 0..<3 {
                let a = Float(s[(y0 * W + x0) * 4 + k]), b = Float(s[(y0 * W + x1) * 4 + k])
                let c = Float(s[(y1 * W + x0) * 4 + k]), d = Float(s[(y1 * W + x1) * 4 + k])
                let v = (1 - ty) * ((1 - tx) * a + tx * b) + ty * ((1 - tx) * c + tx * d)
                base[y * rb + x * 4 + (2 - k)] = UInt8(v.rounded())  // RGBA in, BGRA out
            }
            base[y * rb + x * 4 + 3] = 255
        }
    }
}
CVPixelBufferUnlockBaseAddress(pb!, [])

let input = try MLDictionaryFeatureProvider(dictionary: ["image": MLFeatureValue(pixelBuffer: pb!)])
var out = try model.prediction(from: input)  // warm-up (compiles for the compute units)
var times: [Double] = []
for _ in 0..<30 {
    let t0 = Date()
    out = try model.prediction(from: input)
    times.append(Date().timeIntervalSince(t0) * 1000)
}
times.sort()
print(String(format: "prediction: median %.1f ms, min %.1f ms, max %.1f ms over 30 runs (compute units: all)", times[15], times[0], times[29]))

let ob = out.featureValue(for: "depth")!.imageBufferValue!
CVPixelBufferLockBaseAddress(ob, .readOnly)
let ow = CVPixelBufferGetWidth(ob), oh = CVPixelBufferGetHeight(ob), orb = CVPixelBufferGetBytesPerRow(ob)
precondition(CVPixelBufferGetPixelFormatType(ob) == kCVPixelFormatType_OneComponent16Half)
let obase = CVPixelBufferGetBaseAddress(ob)!
var d = [Float](repeating: 0, count: ow * oh)
for y in 0..<oh {
    let row = obase.advanced(by: y * orb).assumingMemoryBound(to: Float16.self)
    for x in 0..<ow { d[y * ow + x] = Float(row[x]) }
}
CVPixelBufferUnlockBaseAddress(ob, .readOnly)
print("output \(ow) x \(oh), range \(d.min()!) .. \(d.max()!)")

var res = [Float](repeating: 0, count: W * H)
for y in 0..<H {
    for x in 0..<W {
        let fx = (Float(x) + 0.5) * Float(ow) / Float(W) - 0.5, fy = (Float(y) + 0.5) * Float(oh) / Float(H) - 0.5
        let x0 = max(0, min(ow - 1, Int(floor(fx)))), y0 = max(0, min(oh - 1, Int(floor(fy))))
        let x1 = min(ow - 1, x0 + 1), y1 = min(oh - 1, y0 + 1)
        let tx = max(0, min(1, fx - Float(x0))), ty = max(0, min(1, fy - Float(y0)))
        res[y * W + x] = (1 - ty) * ((1 - tx) * d[y0 * ow + x0] + tx * d[y0 * ow + x1]) + ty * ((1 - tx) * d[y1 * ow + x0] + tx * d[y1 * ow + x1])
    }
}
res.withUnsafeBufferPointer { try! Data(buffer: $0).write(to: URL(fileURLWithPath: args[5])) }
