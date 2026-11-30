# AE SDK interface target + toolchain discovery (PiPL tools, kernel tooling).

add_library(ae_sdk INTERFACE)
target_include_directories(ae_sdk SYSTEM INTERFACE
    "${MRD_AE_SDK}/Headers"
    "${MRD_AE_SDK}/Headers/SP"
    "${MRD_AE_SDK}/Util"
    "${MRD_AE_SDK}/Resources"
    "${MRD_AE_SDK}/GPUUtils")

# SDK util sources compiled into aegl (suite acquisition helpers).
set(MRD_AE_SDK_UTIL_SOURCES "${MRD_AE_SDK}/Util/AEFX_SuiteHelper.c")

if(APPLE)
    # PiPL compiler. VERIFY V4 resolved: Rez ships with the Command Line Tools.
    find_program(MRD_REZ Rez HINTS
        /Library/Developer/CommandLineTools/usr/bin
        /Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/bin)
    if(NOT MRD_REZ)
        message(FATAL_ERROR "Rez not found — install Xcode Command Line Tools "
                            "(fallback: implement tools/gen_pipl_binary.py, BACKLOG INF-14)")
    endif()

    # Boost.Preprocessor is needed only to preprocess GPU kernel files.
    if(NOT EXISTS "${MRD_BOOST_INCLUDE}/boost/preprocessor/seq/for_each.hpp")
        message(WARNING "Boost headers not found under MRD_BOOST_INCLUDE=${MRD_BOOST_INCLUDE}; "
                        "Metal kernel preprocessing will fail. brew install boost, or vendor "
                        "boost/preprocessor into third_party/ (BACKLOG note).")
    endif()

    # Stub <metal_*> headers so build-time `clang -E` can preprocess kernels;
    # the real Metal stdlib is re-included at runtime compile (gpu_metal.mm).
    set(MRD_METAL_STUBS "${CMAKE_SOURCE_DIR}/cmake/metal_stubs")
endif()

if(MRD_LINUX_VERIFY)
    # Verification-only build (see root CMakeLists): compile the SDK headers in
    # their macOS configuration via two tiny shims (cmake/linux_shims). MAC_ENV
    # satisfies SPConfig.h; __MACH__ + TargetConditionals.h satisfy AEConfig.h.
    target_include_directories(ae_sdk SYSTEM BEFORE INTERFACE
        "${CMAKE_SOURCE_DIR}/cmake/linux_shims")
    target_compile_definitions(ae_sdk INTERFACE __MACH__ MAC_ENV=1)
    target_compile_options(ae_sdk INTERFACE
        "SHELL:-include ${CMAKE_SOURCE_DIR}/cmake/linux_shims/mrd_linux_shim.h")
    if(NOT EXISTS "${MRD_BOOST_INCLUDE}/boost/preprocessor/seq/for_each.hpp")
        message(FATAL_ERROR "Boost.Preprocessor not found under MRD_BOOST_INCLUDE="
                            "${MRD_BOOST_INCLUDE} (apt install libboost-dev)")
    endif()
    set(MRD_METAL_STUBS "${CMAKE_SOURCE_DIR}/cmake/metal_stubs")
endif()

if(WIN32)
    # ------------------------------------------------------------------
    # UNTESTED until the Windows rig exists (BACKLOG INF-08 / RISKS R2).
    # Mirrors the SDK sample's custom build steps.
    # ------------------------------------------------------------------
    set(MRD_PIPLTOOL "${MRD_AE_SDK}/Resources/PiPLtool.exe")
    if(NOT EXISTS "${MRD_PIPLTOOL}")
        message(FATAL_ERROR "PiPLtool.exe not found in SDK Resources")
    endif()
endif()
