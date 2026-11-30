# Meridian — third-party notices

[NOTICE](NOTICE) lists every third-party item: the ones bundled in this repository (the
Geist lettering of the wordmark, OFL 1.1; the Yale Bright Star Catalogue data and its MIT JSON
conversion) and the ones that are not (the After Effects SDK, Boost, and the model below). This
file gives the details of the depth model, which a user downloads separately.

## Depth Anything V2 (Small), Apple's Core ML conversion

Used by the depth engine's neural backend (MRD Depth Estimate with Method = AI, and the Estimated (AI) Depth Source of the Z
effects: `aegl/src/depth_coreml.mm`, docs/DEPTH_ENGINE.md).

- **Model:** Depth Anything V2, Small variant — monocular relative depth estimation. Lihe Yang, Bingyi Kang, Zilong Huang,
  Zhen Zhao, Xiaogang Xu, Jiashi Feng, Hengshuang Zhao: *Depth Anything V2*, 2024 (arXiv:2406.09414).
  Project: https://github.com/DepthAnything/Depth-Anything-V2
- **Core ML conversion:** Apple, `apple/coreml-depth-anything-v2-small` on Hugging Face
  (https://huggingface.co/apple/coreml-depth-anything-v2-small), file `DepthAnythingV2SmallF16.mlpackage` (about 49.5 MB;
  SHA-256 of `Data/com.apple.CoreML/weights/weight.bin`: `fa60d9b6a155734f59029ebb882fd54e549bfaee3539c1a9cbd2cbbab64a0fed`).
- **License:** Apache License, Version 2.0 (https://www.apache.org/licenses/LICENSE-2.0). Only the Small variant is Apache-2.0;
  the larger Depth Anything V2 variants carry a non-commercial license and are NOT used here.
- **How it is used:** the model is not part of this repository and is not embedded in the plug-ins. The build compiles it
  (`xcrun coremlcompiler compile`) into a `Models` folder next to the plug-in bundles, or `tools/fetch_depth_model.sh` installs
  it by hand; the plug-ins load it at run time. It is unmodified apart from that compilation. The Apache-2.0 text and the
  attribution above travel with any distribution that includes the model.
