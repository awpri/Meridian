# mrdtest — host-side reference tests for mrd_core (no AE, no GPU).
add_executable(mrdtest mrdtest.cpp)
target_link_libraries(mrdtest PRIVATE mrd_core)
target_compile_options(mrdtest PRIVATE
    $<$<CXX_COMPILER_ID:AppleClang,Clang>:-Wall -Wextra>
    $<$<CXX_COMPILER_ID:MSVC>:/W4>)
target_include_directories(mrdtest PRIVATE ${CMAKE_SOURCE_DIR}/aegl/include)  # aegl/ui_rules.h only: no After Effects header
add_test(NAME mrdtest COMMAND mrdtest)

# tools/gen.py's `enabled_when` rules (parsing, validation, the emitted tables): no compiler, no After Effects.
add_test(NAME gen_ui_rules COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_gen_rules.py)

# Analyzed against Live on synthetic shaky footage, and the analysis' match-gate calibration (a minute: not a ctest).
add_executable(stab_analysis_bench stab_analysis_bench.cpp)
target_link_libraries(stab_analysis_bench PRIVATE mrd_core)
target_compile_options(stab_analysis_bench PRIVATE
    $<$<CXX_COMPILER_ID:AppleClang,Clang>:-Wall -Wextra -O2>
    $<$<CXX_COMPILER_ID:MSVC>:/W4>)

# Per-effect Metal parity smoke tests (INF-06): each compiles that effect's
# exact embedded kernel source on the local Metal device and checks GPU-vs-CPU
# parity, without After Effects. One executable per effect — separate binaries,
# so the per-gendir kMrdMetalSource symbols never collide.
function(mrd_add_smoke SLUG SRC TARGET_NAME)
    if(APPLE AND TARGET fx_${SLUG}_kernels)
        add_executable(${TARGET_NAME} ${SRC})
        set_source_files_properties(${SRC} PROPERTIES COMPILE_OPTIONS "-fno-objc-arc")
        # Extra arguments (mrd_aegl and its frameworks) replace mrd_core, which mrd_aegl already brings: listing it twice makes ld warn.
        if(ARGN)
            target_link_libraries(${TARGET_NAME} PRIVATE ${ARGN} "-framework Metal" "-framework Foundation")
        else()
            target_link_libraries(${TARGET_NAME} PRIVATE mrd_core "-framework Metal" "-framework Foundation")
        endif()
        target_include_directories(${TARGET_NAME} PRIVATE "${CMAKE_BINARY_DIR}/gen/${SLUG}")
        add_dependencies(${TARGET_NAME} fx_${SLUG}_kernels)
        add_test(NAME ${TARGET_NAME} COMMAND ${TARGET_NAME})
    endif()
endfunction()

mrd_add_smoke(blur_gauss metal_smoke.mm metal_smoke)   # historical name, blur parity
mrd_add_smoke(sharpen smoke_sharpen.mm smoke_sharpen)
mrd_add_smoke(threshold smoke_threshold.mm smoke_threshold)
mrd_add_smoke(color_tune smoke_color_tune.mm smoke_color_tune)
mrd_add_smoke(glow smoke_glow.mm smoke_glow)
mrd_add_smoke(drop_shadow smoke_drop_shadow.mm smoke_drop_shadow)
mrd_add_smoke(vignette smoke_vignette.mm smoke_vignette)
mrd_add_smoke(film_grain smoke_film_grain.mm smoke_film_grain)
mrd_add_smoke(gradient_radial smoke_gradient_radial.mm smoke_gradient_radial)
mrd_add_smoke(gradient_stops smoke_gradient_stops.mm smoke_gradient_stops)
mrd_add_smoke(mosaic smoke_mosaic.mm smoke_mosaic)
mrd_add_smoke(edge_trace smoke_edge_trace.mm smoke_edge_trace)
mrd_add_smoke(dissolve smoke_dissolve.mm smoke_dissolve)
mrd_add_smoke(through_blur smoke_through_blur.mm smoke_through_blur)
mrd_add_smoke(through_glow smoke_through_glow.mm smoke_through_glow)
# MRD_DEPTH_BENCH=1 also times the plug-in's neural GPU plan with the real network (the model compiled next to the plug-ins).
if(TARGET mrd_aegl)
    mrd_add_smoke(depth_estimate smoke_depth_estimate.mm smoke_depth_estimate mrd_aegl "-framework CoreML" "-framework CoreVideo")
    if(TARGET smoke_depth_estimate)
        target_compile_definitions(smoke_depth_estimate PRIVATE "MRD_BUILD_MODELS_DIR=\"${CMAKE_BINARY_DIR}/plugins/Models\"")
        if(TARGET mrd_depth_model)
            add_dependencies(smoke_depth_estimate mrd_depth_model)
        endif()
    endif()
else()
    mrd_add_smoke(depth_estimate smoke_depth_estimate.mm smoke_depth_estimate)
endif()
mrd_add_smoke(wipe_circle smoke_wipe_circle.mm smoke_wipe_circle)
mrd_add_smoke(wipe_line smoke_wipe_line.mm smoke_wipe_line)

# Stabilize: pipeline states for every kernel + the real RunStabGpu (live, analyzed and the on-device signature gate)
# against the CPU engine. The three GPU backend entry points it needs are supplied by the test on raw Metal buffers,
# so it links no aegl.
if(APPLE AND TARGET fx_stabilize_kernels)
    add_executable(smoke_stabilize smoke_stabilize.mm)
    set_source_files_properties(smoke_stabilize.mm PROPERTIES COMPILE_OPTIONS "-fno-objc-arc;-Wall;-Wextra")
    target_link_libraries(smoke_stabilize PRIVATE mrd_core ae_sdk "-framework Metal" "-framework Foundation")
    target_include_directories(smoke_stabilize PRIVATE "${CMAKE_BINARY_DIR}/gen/stabilize"
                               "${CMAKE_SOURCE_DIR}/aegl/include" "${CMAKE_SOURCE_DIR}/core/kernels")
    add_dependencies(smoke_stabilize fx_stabilize_kernels)
    add_test(NAME smoke_stabilize COMMAND smoke_stabilize)
endif()

# The gradient-stops Effect Controls glue (aegl/src/stops_ui.cpp — the real DrawBot
# build, which the Linux rig replaces with a stub) driven with synthetic PF_Cmd_EVENT
# calls through aegl::DispatchMain against a minimal fake host.
if(APPLE AND TARGET mrd_aegl)
    add_executable(stops_ui_events stops_ui_events.cpp)
    target_link_libraries(stops_ui_events PRIVATE mrd_aegl)
    target_compile_options(stops_ui_events PRIVATE -Wall -Wextra)
    add_test(NAME stops_ui_events COMMAND stops_ui_events)
endif()

# The neural depth backend's measurements (docs/DEPTH_ENGINE.md): rank correlation, stability and speed of the Core ML network
# against the classical estimator on the synthetic scenes. Not a test (no pass / fail, needs the model); run it by hand:
#   build/tests/bench_depth_ai [all | aspect | stability | speed]
if(APPLE AND TARGET mrd_aegl)
    add_executable(bench_depth_ai bench_depth_ai.mm)
    set_source_files_properties(bench_depth_ai.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(bench_depth_ai PRIVATE mrd_aegl mrd_core "-framework CoreML" "-framework CoreVideo" "-framework Foundation")
    target_compile_definitions(bench_depth_ai PRIVATE "MRD_BUILD_MODELS_DIR=\"${CMAKE_BINARY_DIR}/plugins/Models\"")
    target_compile_options(bench_depth_ai PRIVATE -Wall -Wextra)

    # The test: the plug-ins' Core ML path (SharedDepthNet behind the neural backend, aegl::DepthEstimator) against a direct run
    # of the model, the missing-model fallbacks, the cache and the threads. SKIPPED (exit 77) when the model is not built.
    add_executable(smoke_depth_coreml smoke_depth_coreml.mm)
    set_source_files_properties(smoke_depth_coreml.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(smoke_depth_coreml PRIVATE mrd_aegl mrd_core "-framework CoreML" "-framework CoreVideo" "-framework Foundation")
    target_compile_definitions(smoke_depth_coreml PRIVATE "MRD_BUILD_MODELS_DIR=\"${CMAKE_BINARY_DIR}/plugins/Models\"")
    target_compile_options(smoke_depth_coreml PRIVATE -Wall -Wextra)
    if(TARGET mrd_depth_model)
        add_dependencies(smoke_depth_coreml mrd_depth_model)
    endif()
    add_test(NAME smoke_depth_coreml COMMAND smoke_depth_coreml)
    set_tests_properties(smoke_depth_coreml PROPERTIES SKIP_RETURN_CODE 77)
endif()

# The AEGL Metal shim's kernel table: its size and its loud failure (the real GpuDeviceSetup, a fake device suite).
if(APPLE AND MRD_BUILD_PLUGINS)
    add_executable(smoke_gpu_table smoke_gpu_table.mm)
    set_source_files_properties(smoke_gpu_table.mm PROPERTIES COMPILE_OPTIONS "-fno-objc-arc")
    target_include_directories(smoke_gpu_table PRIVATE ${CMAKE_SOURCE_DIR}/aegl/src)
    target_link_libraries(smoke_gpu_table PRIVATE mrd_aegl "-framework Metal" "-framework Foundation")
    add_test(NAME smoke_gpu_table COMMAND smoke_gpu_table)
endif()

# Generic wipe smoke, compiled once per shape (see smoke_wipe_generic.mm).
function(mrd_add_wipe_smoke SLUG SHAPE_ID)
    mrd_add_smoke(${SLUG} smoke_wipe_generic.mm smoke_${SLUG})
    if(TARGET smoke_${SLUG})
        target_compile_definitions(smoke_${SLUG} PRIVATE MRD_SMOKE_SHAPE=${SHAPE_ID})
    endif()
endfunction()
mrd_add_wipe_smoke(wipe_rect 1)
mrd_add_wipe_smoke(wipe_clock 2)
mrd_add_wipe_smoke(wipe_rings 3)
mrd_add_wipe_smoke(wipe_stripes 4)
mrd_add_wipe_smoke(wipe_checker 5)
mrd_add_wipe_smoke(wipe_dots 6)
mrd_add_wipe_smoke(wipe_diffuse 7)
mrd_add_wipe_smoke(wipe_wedge 8)
mrd_add_wipe_smoke(wipe_star 9)
mrd_add_wipe_smoke(wipe_wedge2 10)
mrd_add_wipe_smoke(wipe_wedge4 11)
mrd_add_wipe_smoke(wipe_tiles 12)
mrd_add_wipe_smoke(wipe_pointillize 13)
# Shape 14 = the shared FBM body; all four flavors register so each binary's
# own embedded kernel source is compile+parity checked.
mrd_add_wipe_smoke(wipe_plasma 14)
mrd_add_wipe_smoke(wipe_cloud 14)
mrd_add_wipe_smoke(wipe_blob 14)
mrd_add_wipe_smoke(wipe_flux 14)
# 15/16 = the shared Worley body (mode: cellular walls vs bubble discs).
mrd_add_wipe_smoke(wipe_cellular 15)
mrd_add_wipe_smoke(wipe_bubble 16)
mrd_add_wipe_smoke(wipe_weave 17)
mrd_add_wipe_smoke(wipe_moire 18)

# ---------------------------------------------------------------------------
# macOS mock-host rig (opt-in: -DMRD_METAL_RIG=ON). The Linux rig below, with the GPU worlds on Metal instead of
# OpenCL, driving the BUILT plug-in binaries (dlopen) through their real EffectMain: GLOBAL_SETUP, PARAMS_SETUP,
# GPU_DEVICE_SETUP (the shipped Metal compile + one pipeline state per kernel), SMART_PRE_RENDER, SMART_RENDER and
# SMART_RENDER_GPU on a mock host, with the same checks as fxtest_main.cpp (rects, ROI == crop, GPU vs CPU, 8 / 16 / 32
# bpc, HDR, half resolution, cache honesty) against the tolerances of each manifest's [test] table. No After Effects.
option(MRD_METAL_RIG "macOS: build fxtest_metal_<slug>, the mock-host rig on Metal (tests/host)" OFF)
# The mock host with its GPU worlds on Metal: used by the rig below and by the Analyze-button test of an effect
# (fxtest_stabilize_analysis), which is always built (it is one executable, not one per plug-in).
if(APPLE AND MRD_BUILD_PLUGINS)
    add_library(mrdhost_metal STATIC host/mock_host.cpp host/mock_gpu_metal.mm)
    set_source_files_properties(host/mock_gpu_metal.mm PROPERTIES COMPILE_OPTIONS "-fno-objc-arc")
    target_compile_definitions(mrdhost_metal PUBLIC MRD_HOST_METAL=1)
    target_include_directories(mrdhost_metal PUBLIC host ${CMAKE_SOURCE_DIR}/aegl/include)
    target_link_libraries(mrdhost_metal PUBLIC ae_sdk mrd_core "-framework Metal" "-framework Foundation")  # aegl.h includes mrd/gradstops.h
    target_compile_options(mrdhost_metal PRIVATE $<$<CXX_COMPILER_ID:AppleClang,Clang>:-Wall -Wextra>)

    # Stabilize's Analyze / Reset Analysis buttons end to end on the mock host, through the BUILT plug-in's real EffectMain
    # (host/fx_loader.cpp): the hidden analysis param and its arbitrary-data callbacks, the button routing, the layer
    # checkouts of the analysis, the status line, PreRender's read of the value the render project holds, Analyzed vs Live on
    # the CPU and the Metal path, the signature gate. No After Effects.
    if(TARGET fx_stabilize)
        add_executable(fxtest_stabilize_analysis host/analysis_stabilize_main.cpp host/fx_loader.cpp)
        target_include_directories(fxtest_stabilize_analysis PRIVATE "${CMAKE_BINARY_DIR}/gen/stabilize")
        target_compile_definitions(fxtest_stabilize_analysis PRIVATE "MRD_FX_PLUGIN=\"$<TARGET_FILE:fx_stabilize>\"")
        target_link_libraries(fxtest_stabilize_analysis PRIVATE mrdhost_metal mrd_core)
        target_compile_options(fxtest_stabilize_analysis PRIVATE $<$<CXX_COMPILER_ID:AppleClang,Clang>:-Wall -Wextra>)
        add_dependencies(fxtest_stabilize_analysis fx_stabilize)
        add_test(NAME fxtest_stabilize_analysis COMMAND fxtest_stabilize_analysis)
        # The 16384-frame cap (an analysis of that many frames of a tiny layer: about half a minute) on its own.
        add_test(NAME fxtest_stabilize_analysis_cap COMMAND fxtest_stabilize_analysis --cap)
    endif()
endif()
if(APPLE AND MRD_BUILD_PLUGINS AND MRD_METAL_RIG)
    get_property(fx_list GLOBAL PROPERTY MRD_FXTEST_EFFECTS)
    foreach(entry ${fx_list})
        string(REPLACE "|" ";" parts "${entry}")
        list(GET parts 0 slug)
        list(GET parts 1 gendir)
        set(t fxtest_metal_${slug})
        add_executable(${t} host/fxtest_main.cpp host/fx_loader.cpp)
        target_include_directories(${t} PRIVATE "${gendir}")
        target_compile_definitions(${t} PRIVATE "MRD_FX_PLUGIN=\"$<TARGET_FILE:fx_${slug}>\"")
        # fxtest_main.cpp's gradient-stops checks use mrd_core's codec (mrd/gradstops.h).
        target_link_libraries(${t} PRIVATE mrdhost_metal mrd_core)
        target_compile_options(${t} PRIVATE $<$<CXX_COMPILER_ID:AppleClang,Clang>:-Wall -Wextra>)
        add_dependencies(${t} fx_${slug})
        add_test(NAME ${t} COMMAND ${t})
        set_tests_properties(${t} PROPERTIES LABELS "metalrig")
    endforeach()
endif()

# ---------------------------------------------------------------------------
# Linux verification rig (tests/host): every plugin driven end-to-end through
# a mock AE host, GPU kernels on OpenCL (POCL). One fxtest_<slug> per effect,
# built from that effect's own objects. See tests/host/fxtest_main.cpp.
if(MRD_LINUX_VERIFY AND MRD_BUILD_PLUGINS)
    find_package(OpenCL REQUIRED)

    # aegl with the OpenCL rig backend in place of gpu_stub/gpu_metal.
    add_library(mrd_aegl_rig STATIC
        ${CMAKE_SOURCE_DIR}/aegl/src/dispatch.cpp
        ${CMAKE_SOURCE_DIR}/aegl/src/params.cpp
        ${CMAKE_SOURCE_DIR}/aegl/src/analysis.cpp
        ${CMAKE_SOURCE_DIR}/aegl/src/render_cpu.cpp
        ${CMAKE_SOURCE_DIR}/aegl/src/arb_stops.cpp
        ${CMAKE_SOURCE_DIR}/aegl/src/stops_ui_stub.cpp
        ${CMAKE_SOURCE_DIR}/aegl/src/depth_coreml_stub.cpp
        ${MRD_AE_SDK_UTIL_SOURCES}
        host/gpu_opencl.cpp)
    target_include_directories(mrd_aegl_rig PUBLIC ${CMAKE_SOURCE_DIR}/aegl/include
                               PRIVATE ${CMAKE_SOURCE_DIR}/aegl/src host)
    target_compile_definitions(mrd_aegl_rig PRIVATE MRD_GPU_OPENCL_RIG=1)
    target_link_libraries(mrd_aegl_rig PUBLIC ae_sdk mrd_core OpenCL::OpenCL)
    target_compile_options(mrd_aegl_rig PRIVATE
        $<$<CXX_COMPILER_ID:Clang>:-Wall -Wextra>)

    add_library(mrdhost STATIC host/mock_host.cpp)
    target_include_directories(mrdhost PUBLIC host)
    target_link_libraries(mrdhost PUBLIC mrd_aegl_rig ae_sdk OpenCL::OpenCL)
    target_compile_options(mrdhost PRIVATE $<$<CXX_COMPILER_ID:Clang>:-Wall -Wextra>)

    get_property(fx_list GLOBAL PROPERTY MRD_FXTEST_EFFECTS)
    foreach(entry ${fx_list})
        string(REPLACE "|" ";" parts "${entry}")
        list(GET parts 0 slug)
        list(GET parts 1 gendir)
        list(GET parts 2 has_gpu)
        set(t fxtest_${slug})
        add_executable(${t} host/fxtest_main.cpp $<TARGET_OBJECTS:fx_${slug}_obj>)
        target_include_directories(${t} PRIVATE "${gendir}" host)
        target_link_libraries(${t} PRIVATE mrdhost mrd_aegl_rig mrd_core)
        target_compile_options(${t} PRIVATE $<$<CXX_COMPILER_ID:Clang>:-Wall -Wextra>)
        if(has_gpu)
            target_compile_definitions(${t} PRIVATE MRD_HAS_OPENCL_SOURCE=1)
            add_dependencies(${t} fx_${slug}_kernels)
        endif()
        add_test(NAME ${t} COMMAND ${t})
        set_tests_properties(${t} PROPERTIES LABELS "fxtest")
        if(has_gpu)
            list(APPEND metal_sources "${gendir}/${slug}_metal.i")
        endif()
    endforeach()

    # INF-09 on the Linux .so binaries (same strict reviewed allowlist policy).
    add_test(NAME thread_safety_scan
             COMMAND "${CMAKE_SOURCE_DIR}/tools/run_thread_safety_linux.sh" "${CMAKE_BINARY_DIR}/plugins")
    set_tests_properties(thread_safety_scan PROPERTIES LABELS "lint")

    # Metal-dialect type check of every embedded Metal source (no Apple
    # toolchain needed; see tools/metal_lint/prelude.h for what it models).
    if(metal_sources)
        add_test(NAME metal_lint
                 COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/metal_lint/metal_lint.py"
                         ${metal_sources})
        set_tests_properties(metal_lint PROPERTIES LABELS "lint")
    endif()
endif()
