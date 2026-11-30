<h1><img src="docs/assets/wordmark.svg" alt="Meridian" width="380"></h1>

**Visual effects for After Effects, in the open.** Light, blur, distortion, film, texture and transitions: 297 native effects, on the GPU.

[![Build checks](https://github.com/awpri/Meridian/actions/workflows/build-checks.yml/badge.svg?branch=main)](https://github.com/awpri/Meridian/actions/workflows/build-checks.yml)
[![Status: public alpha](https://img.shields.io/badge/status-public_alpha-orange.svg)](CHANGELOG.md)
[![License: Apache 2.0](https://img.shields.io/badge/license-Apache_2.0-blue.svg)](LICENSE)
[![Effects: 297](https://img.shields.io/badge/effects-297-c8873a.svg)](docs/effects.md)
[![macOS: Apple silicon](https://img.shields.io/badge/macOS-Apple_silicon-555.svg)](docs/getting-started.md)
[![GPU: Metal](https://img.shields.io/badge/GPU-Metal-9b8ec4.svg)](docs/ARCHITECTURE.md)

[**Get started**](docs/getting-started.md) · [**Effect catalog**](docs/effects.md) · [**Documentation**](docs/index.md) · [**Architecture**](docs/ARCHITECTURE.md) · [**Contribute**](CONTRIBUTING.md)

Meridian is an open-source suite of plug-ins for Adobe After Effects, written in C++
against Adobe's effect SDK. Each effect renders in 32-bit float with a CPU path and a
Metal GPU path that are checked against each other, supports Multi-Frame Rendering,
and keys After Effects' cache correctly. Glows, lens flares, depth of field from an
estimated depth map, film looks, procedural textures and 66 transitions are included.

![A grid of Meridian effects rendered by the plug-ins](docs/assets/hero.png)

[What's in this alpha →](CHANGELOG.md)

## What's in the suite

| Category | Effects | For example |
| --- | ---: | --- |
| Blur & Focus | 24 | Gauss, directional and motion blur, lens defocus with shaped bokeh, Z Defocus from a depth map |
| Light | 41 | Glow, layered glow, lens flare, light rays, glint, energy zap, aurora, night sky |
| Stylize | 40 | Edge trace, emboss, halftone, oil paint, crosshatch, pixel sort, cartoon |
| Distort | 35 | Fisheye, kaleidoscopes, vortex, waves, puddle ripples, fly's-eye lenses, infinite zoom |
| Generate | 31 | Clouds, plasma, gradients (one with an on-panel stop editor), cells, weave, moiré |
| Color | 13 | Color tune, color space, color matrix, threshold, tint, beauty |
| Film | 19 | Film grain, film look, film burn, dust, bleach bypass, deflicker, vignette |
| Time | 17 | Echo, feedback, time displacement, time slice, retime, stabilize with an Analyze button |
| Transitions | 66 | 23 wipes with border, glow, timing gradient and auto timing; dissolves through blur, glow, flare and more |
| Utility | 11 | Depth estimate, matte tools, set matte, drop shadow, Z fog |

Every effect has an entry in the [effect catalog](docs/effects.md). The code,
algorithms and descriptions are original to this project; effect names use plain
visual-effects terms.

## Built for After Effects

| What you get | How Meridian does it |
| --- | --- |
| Quality at every bit depth | 8, 16 and 32 bits per channel, premultiplied alpha handled throughout, HDR values kept in float. |
| Speed | Metal kernels for every effect, compiled at first use; CPU fallback when the GPU is off. |
| Correct caching | Effects that change over time or read analysis or depth key After Effects' render cache accordingly. |
| Depth without a depth pass | A classical depth estimator, and an optional Core ML network (Depth Anything V2 Small) for difficult footage. |
| Controls that fit the task | A gradient stop editor in the Effect Controls panel, an Analyze button for stabilization, collapsible groups. |
| Safe with saved projects | Parameters are append-only, so new options open at defaults that render as before. |

## Build and install

Meridian is built from source for now. You need a Mac with Apple silicon, Xcode or
its Command Line Tools, CMake, Python 3.11+, Boost headers, and the **After Effects
C++ SDK**, which Adobe distributes separately ([developer.adobe.com/after-effects](https://developer.adobe.com/after-effects/)).

```bash
brew install cmake python@3.12 boost
git clone https://github.com/awpri/Meridian.git
cd Meridian
cmake -S . -B build -DMRD_AE_SDK="/path/to/AfterEffectsSDK/Examples"
cmake --build build -j"$(sysctl -n hw.ncpu)"
```

The bundles are in `build/plugins/`. Copy them into a folder inside After Effects'
`Plug-ins` folder, or let every build do it with `-DMRD_INSTALL_DIR`, then restart
After Effects: the effects are in the **Effect** menu, under the *Meridian*
categories. The neural depth backend needs a one-time model download:
`tools/fetch_depth_model.sh`.

[Requirements, getting the SDK, installing, the depth model and troubleshooting →](docs/getting-started.md)

## Install with your AI assistant

Copy this prompt into an assistant with terminal access:

```text
Build and install Meridian from https://github.com/awpri/Meridian using its README
and docs/getting-started.md. Check that I have a Mac with Apple silicon, Xcode
or its Command Line Tools, CMake, Python 3.11+ and Boost headers; ask before
installing anything with Homebrew. Use a new clone. The After Effects SDK
is not in the repository and needs my Adobe sign-in: ask me to download it and
tell you where it is. Do not use sudo or modify shell startup files.

Configure with -DMRD_AE_SDK pointing at the SDK's Examples folder, build, and run
build/tests/mrdtest. Show me the result. Then ask which After Effects Plug-ins
folder to install into before copying anything there (creating it needs my
password once), and ask before downloading the optional depth model.
```

## Status

This is an **alpha**. All 297 effects build and pass the engine's unit tests. In the
mock-host rig, which runs each plug-in's real entry point with randomized settings
(CPU against GPU, 8 and 16 bits against 32, region-of-interest and half-resolution
renders, exact transition endpoints and cache keys), 285 pass every check; the other 12
differ between CPU and GPU in a few settings and are listed in
[BACKLOG.md](BACKLOG.md#known-gpu-differences). Most effects have not yet had their
in-After-Effects review ([docs/QA_CHECKLIST.md](docs/QA_CHECKLIST.md) says what it
covers). macOS on Apple silicon is the only platform for now; Windows is planned.

## Documentation

- [Get started](docs/getting-started.md) — requirements, building, installing, the depth model.
- [Effect catalog](docs/effects.md) — every effect and what it does.
- [Architecture](docs/ARCHITECTURE.md) — how the suite is built on the SDK, and why.
- [Depth engine](docs/DEPTH_ENGINE.md) — the classical estimator and the Core ML backend.
- [QA checklist](docs/QA_CHECKLIST.md) — the in-host review each effect gets.
- [Development workflow](docs/WORKFLOW.md) — commit, test and verification rules.
- [Roadmap](BACKLOG.md) and [changelog](CHANGELOG.md).
- [Release guide](docs/public-release-guide.md) — how a public source release is prepared.

## Contributing

Bug reports, suggestions and forks are welcome. Pull requests are by invitation
only; [open an issue](https://github.com/awpri/Meridian/issues/new/choose) to
discuss a change before submitting one. Reviews and support are provided as time
permits. See [CONTRIBUTING.md](CONTRIBUTING.md) and [SECURITY.md](SECURITY.md).

## License

[Apache License 2.0](LICENSE). Copyright 2026 awpri and Meridian contributors.
See [NOTICE](NOTICE) for the project notice and third-party attributions. The
After Effects SDK is not included and is used under Adobe's own terms.

After Effects is a trademark of Adobe. Meridian is an independent project, not
affiliated with or endorsed by Adobe or any other effects vendor.
