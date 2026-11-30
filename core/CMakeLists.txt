# mrd_core — host-agnostic effect math. No AE headers, ever.
# core/kernels holds shared single-source GPU kernel includes plus the C++
# mirrors of their value-struct ABIs (mrd_kernel_values.h).
add_library(mrd_core STATIC
    src/blur.cpp
    src/sharpen.cpp
    src/pointops.cpp
    src/color.cpp
    src/glow.cpp
    src/dropshadow.cpp
    src/vignette.cpp
    src/grain.cpp
    src/gradient.cpp
    src/gradstops.cpp
    src/gradstops_render.cpp
    src/gradbar.cpp
    src/mosaic.cpp
    src/edgetrace.cpp
    src/transition.cpp
    src/transition_x.cpp
    src/warps.cpp
    src/kaleido.cpp
    src/colorops.cpp
    src/texture.cpp
    src/gather.cpp
    src/chanblur.cpp
    src/relief.cpp
    src/blend.cpp
    src/motion.cpp
    src/convolve.cpp
    src/timeops.cpp
    src/stabilize.cpp
    src/stabilize_fast.cpp
    src/stabsolve.cpp
    src/stabcache.cpp
    src/stabanalyze.cpp
    src/colorspace.cpp
    src/looks.cpp
    src/nightsky.cpp
    src/flow.cpp
    src/depth.cpp
    src/depth_net.cpp
    src/zcomp.cpp
    src/hotspot.cpp
    src/zapfan.cpp
    src/freelens.cpp
    src/infill.cpp
    src/cellavg.cpp
    src/glowfx.cpp
    src/light3d.cpp)
target_include_directories(mrd_core PUBLIC include kernels)
# The project builds without a build type (no -O flag), and the depth engine's CPU path (a few million
# float operations per 1080p frame, plus the motion field it runs on its working grid) is the one CPU path
# heavy enough to feel it: ~1.4 s per frame unoptimized against ~0.07-0.2 s at -O2 (docs/DEPTH_ENGINE.md).
# Optimize just these files (the neural backend's per-frame resampling is the same kind of loop) when no build type is set; flow.cpp is integer arithmetic, so its results
# do not change, and depth.cpp's float stages agree with the device to float rounding either way.
# stabilize_fast.cpp (the analysis' luma planes and S tables) is integer / byte arithmetic apart from the luma of a
# pixel, which every depth reads as the same one-expression float: optimizing it cannot change what Stabilize renders
# (its Live path stays in stabilize.cpp, compiled as before).
set_source_files_properties(src/depth.cpp src/depth_net.cpp src/flow.cpp src/stabilize_fast.cpp PROPERTIES COMPILE_OPTIONS
    "$<$<AND:$<STREQUAL:$<CONFIG>,>,$<CXX_COMPILER_ID:AppleClang,Clang,GNU>>:-O2>;$<$<AND:$<STREQUAL:$<CONFIG>,>,$<CXX_COMPILER_ID:MSVC>>:/O2>")
target_compile_options(mrd_core PRIVATE
    $<$<CXX_COMPILER_ID:AppleClang,Clang>:-Wall -Wextra>
    $<$<CXX_COMPILER_ID:MSVC>:/W4>)
