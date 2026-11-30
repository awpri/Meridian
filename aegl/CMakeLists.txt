# mrd_aegl — the AE glue layer. The only target that includes AE headers.
add_library(mrd_aegl STATIC
    src/dispatch.cpp
    src/params.cpp
    src/analysis.cpp
    src/render_cpu.cpp
    src/arb_stops.cpp
    ${MRD_AE_SDK_UTIL_SOURCES})

# The gradient-stops Effect Controls UI draws with DrawBot (host UI). The Linux
# verification rig has none (the mock host never sends PF_Cmd_EVENT), so it gets
# the no-op stub; macOS and Windows build the real control. Only effects whose
# generated registration references aegl::kStopsHooks ever link either.
if(MRD_LINUX_VERIFY)
    target_sources(mrd_aegl PRIVATE src/stops_ui_stub.cpp)
else()
    target_sources(mrd_aegl PRIVATE src/stops_ui.cpp)
endif()

if(APPLE)
    target_sources(mrd_aegl PRIVATE src/gpu_metal.mm src/depth_coreml.mm)
    # Manual retain/release, matching the SDK sample.
    set_source_files_properties(src/gpu_metal.mm PROPERTIES COMPILE_OPTIONS "-fno-objc-arc")
    # The Core ML network behind the depth engine's neural backend: ARC (the objects it keeps in its C++ engine struct
    # are retained void*). Only the effects that offer Estimated (AI) reference it, so only they link CoreML / CoreVideo
    # (the manifest's `depth_ai_item`, cmake/MrdEffect.cmake).
    set_source_files_properties(src/depth_coreml.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
else()
    target_sources(mrd_aegl PRIVATE src/gpu_stub.cpp src/depth_coreml_stub.cpp)
endif()

target_include_directories(mrd_aegl PUBLIC include)
target_link_libraries(mrd_aegl PUBLIC ae_sdk mrd_core)
target_compile_options(mrd_aegl PRIVATE
    $<$<CXX_COMPILER_ID:AppleClang,Clang>:-Wall -Wextra>
    $<$<CXX_COMPILER_ID:MSVC>:/W4>)

if(APPLE)
    target_link_libraries(mrd_aegl PUBLIC "-framework Foundation" "-framework Metal")
endif()
