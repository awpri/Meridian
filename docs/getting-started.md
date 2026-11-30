# Get started

Meridian is built from source for now; there are no prebuilt downloads yet. A build
takes a few minutes and produces one `.plugin` bundle per effect.

## Requirements

- A Mac with **Apple silicon**. The build targets arm64 and macOS 11 or later.
- **After Effects.** The suite is built against the After Effects 25.6 SDK, the SDK
  for After Effects 2026, and tested in After Effects (Beta). Earlier versions are
  untested.
- **Apple's developer tools:** Xcode, or the Command Line Tools
  (`xcode-select --install`). The plug-ins build with either. Compiling the
  optional depth model (below) needs Xcode's `coremlcompiler`.
- **CMake** 3.24 or later, **Python** 3.11 or later and the **Boost** headers:
  `brew install cmake python@3.12 boost`. (macOS's own `python3` is 3.9, which is too
  old.) Boost is used only to preprocess the GPU kernels.
- The **After Effects C++ SDK**, which is not included in this repository.

### Get the After Effects SDK

Adobe distributes the SDK free of charge with an Adobe account, from the
[After Effects developer site](https://developer.adobe.com/after-effects/). Download
the macOS C++ SDK (25.6 or later) and unpack it completely: recent downloads contain a
second compressed archive and an extraction script, so follow the instructions that
come with the download. You need the path of the SDK's `Examples` folder, the one that
contains `Headers/AE_Effect.h` (for the 25.6 SDK,
`ae25.6_61.64bit.AfterEffectsSDK/Examples`). Use the SDK under Adobe's terms; it must
not be committed to a fork of this repository.

## Build

```bash
git clone https://github.com/awpri/Meridian.git
cd Meridian
cmake -S . -B build -DMRD_AE_SDK="/path/to/AfterEffectsSDK/Examples"
cmake --build build -j"$(sysctl -n hw.ncpu)"
```

The bundles appear in `build/plugins/`. The build prints `0` compiler warnings on a
supported toolchain; anything else is worth a [bug report](https://github.com/awpri/Meridian/issues/new/choose).

| Option | Default | Use |
| --- | --- | --- |
| `MRD_AE_SDK` | `afterEffectsSDKInside/…/Examples` in the checkout | The SDK's `Examples` folder. |
| `MRD_INSTALL_DIR` | empty (off) | Copy the bundles there after every build (see below). |
| `MRD_BOOST_INCLUDE` | `/opt/homebrew/include` | Folder that contains `boost/`. |
| `MRD_DEPTH_MODEL_DIR` | empty | Folder with the depth model package, if not in `models/`. |
| `MRD_BUILD_PLUGINS` | `ON` | `OFF` builds only the engine and its tests (no SDK needed). |
| `MRD_BUILD_TESTS` | `ON` | Build the unit tests and GPU smoke tests. |
| `MRD_METAL_RIG` | `OFF` | Build the mock-host rig (`ctest -L metalrig`). |

## Install into After Effects

Put the bundles in a folder inside After Effects' `Plug-ins` folder, then restart
After Effects. That folder belongs to the system, so create Meridian's folder once and
make it yours (this asks for your password; use your own version's folder name, for
example `Adobe After Effects (Beta)`):

```bash
PLUGINS="/Applications/Adobe After Effects 2026/Plug-ins/Meridian"
sudo mkdir -p "$PLUGINS" && sudo chown "$USER" "$PLUGINS"
```

Then let every build copy the bundles there:

```bash
cmake -S . -B build -DMRD_INSTALL_DIR="$PLUGINS"
cmake --build build
```

The copy never deletes other plug-ins. If the folder is not writable, the build says
so and the bundles stay in `build/plugins/`. Alternatively, `tools/deploy_mac.sh`
copies the bundles into Adobe's shared MediaCore plug-in folder, asking for your
password.

The effects are in the **Effect** menu under the *Meridian* categories, for example
*Meridian Light*. Every
effect has a GPU path; it is used when the project's renderer is set to Mercury GPU
Acceleration (Metal) under **File › Project Settings › Video Rendering and Effects**.

To uninstall, quit After Effects and delete the folder you installed into.

## The depth model (optional)

MRD Depth Estimate's **AI** method and the **Estimated (AI)** depth source of the
Z effects use Depth Anything V2 Small, converted to Core ML by Apple (Apache 2.0;
see [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md)). The model is not in this
repository. Without it, those options fall back to the classical estimator and say so.

```bash
tools/fetch_depth_model.sh
```

The script downloads the package (about 50 MB) from Hugging Face, checks its hash,
compiles it and installs it in `~/Library/Application Support/Meridian/Models`.
Alternatively, place `DepthAnythingV2SmallF16.mlpackage` in `models/` before
building; the build compiles it into `build/plugins/Models`, next to the bundles,
and installs it with them. [The depth engine](DEPTH_ENGINE.md) describes both
backends.

## Check the build

```bash
build/tests/mrdtest                 # the engine's unit tests
(cd build && ctest -R "smoke|gen_ui")
tools/run_thread_safety.sh          # no writable globals in any plug-in
```

`mrdtest` prints `PASSED` and its check count. The smoke tests run the GPU kernels of
a representative set of effects on Metal and compare them with the CPU. The mock-host
rig drives every plug-in (`-DMRD_METAL_RIG=ON` in a separate build folder, then
`ctest -L metalrig`); the effects it still flags are listed in
[BACKLOG.md](../BACKLOG.md#known-gpu-differences).

## Troubleshooting

- **"After Effects SDK not found"**: `MRD_AE_SDK` must point at the folder that
  contains `Headers/AE_Effect.h`. Delete `build/CMakeCache.txt` after changing it.
- **"Could NOT find Python3 … unsuitable version"**: install a newer Python
  (`brew install python@3.12`) and delete `build/CMakeCache.txt`.
- **"Boost headers not found"**: `brew install boost`, or set `MRD_BOOST_INCLUDE`.
- **"could not install into …"**: the install folder is not writable; see
  [Install into After Effects](#install-into-after-effects). The bundles are in
  `build/plugins/`.
- **The effects do not appear**: the bundles must be inside a `Plug-ins` folder of
  the After Effects you run. Restart After Effects after copying.
- **Effects render on the CPU only**: check the project's renderer setting above.
  The first GPU render of each effect compiles its kernel, which takes a moment.
