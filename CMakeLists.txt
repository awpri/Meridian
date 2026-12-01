# Meridian — root build orchestration (INF-01). CMake replaces per-effect
# Xcode/VS projects; every custom step replicates the SDK sample's build.
cmake_minimum_required(VERSION 3.24)
project(Meridian LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(APPLE)
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 17)
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64")   # Apple Silicon native; x86_64 optional later
    endif()
    if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
        set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0")
    endif()
endif()

# The After Effects SDK is not part of this repository (Adobe's terms): download it from Adobe and point MRD_AE_SDK at
# its Examples folder (docs/getting-started.md). The default is where a copy unpacked into the checkout would sit.
set(MRD_AE_SDK "${CMAKE_SOURCE_DIR}/afterEffectsSDKInside/ae25.6_61.64bit.AfterEffectsSDK/Examples"
    CACHE PATH "After Effects SDK 'Examples' directory (25.6 SDK — current for AE 2026)")
if(APPLE)
    set(_mrd_boost_default "/opt/homebrew/include")
else()
    set(_mrd_boost_default "/usr/include")
endif()
set(MRD_BOOST_INCLUDE "${_mrd_boost_default}"
    CACHE PATH "Directory containing boost/ (Boost.Preprocessor headers, kernel preprocessing only)")

# Linux is a VERIFICATION host (AE does not run there): plugins build as .so
# for compile/link checking, and tests/host drives them through a mock AE host
# with GPU kernels executed on OpenCL (POCL). Nothing built here ships.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(MRD_LINUX_VERIFY ON)
else()
    set(MRD_LINUX_VERIFY OFF)
endif()

option(MRD_BUILD_PLUGINS "Build the AE plugins (needs the AE SDK)" ON)
option(MRD_BUILD_TESTS "Build the mrdtest host-side harness" ON)
# macOS: with MRD_INSTALL_DIR set, every build also installs the bundles into that folder (After Effects' Plug-ins
# folder or a subfolder of it; empty = off, the default), together with the depth AI model (its Models/ folder: cmake/DepthModel.cmake).
# Skipped when the folder's parent is absent.
set(MRD_INSTALL_DIR "" CACHE PATH
    "Folder the built .plugin bundles are copied into after each build, e.g. '/Applications/Adobe After Effects 2026/Plug-ins/Meridian' (macOS; empty = off)")

find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)

add_subdirectory(core)

if(MRD_BUILD_PLUGINS)
    if(NOT EXISTS "${MRD_AE_SDK}/Headers/AE_Effect.h")
        message(FATAL_ERROR "After Effects SDK not found at MRD_AE_SDK=${MRD_AE_SDK}\n"
            "The SDK is not included in this repository. Download the After Effects C++ SDK (25.6 or later) from "
            "https://developer.adobe.com/after-effects/ and configure with -DMRD_AE_SDK=<SDK>/Examples, "
            "or build only the engine and its tests with -DMRD_BUILD_PLUGINS=OFF. See docs/getting-started.md.")
    endif()

    # macOS bundle metadata (cmake/Info.plist.in). Each bundle's identifier is MRD_BUNDLE_ID_PREFIX plus its match name
    # without the suite prefix (io.github.awpri.meridian.Moon for MRD_Moon); match names are frozen, so identifiers are
    # too. The prefix is a reverse-DNS name of the publisher: a fork that distributes its own builds sets its own. The
    # copyright line is suite.toml's.
    set(MRD_BUNDLE_ID_PREFIX "io.github.awpri.meridian"
        CACHE STRING "Reverse-DNS prefix of the plug-in bundle identifiers (macOS Info.plist)")
    if(NOT MRD_BUNDLE_ID_PREFIX MATCHES "^[A-Za-z0-9-]+(\\.[A-Za-z0-9-]+)+$")
        message(FATAL_ERROR "MRD_BUNDLE_ID_PREFIX='${MRD_BUNDLE_ID_PREFIX}' is not a reverse-DNS name "
            "(letters, digits and hyphens, separated by periods)")
    endif()
    foreach(key prefix copyright)
        file(STRINGS "${CMAKE_SOURCE_DIR}/suite.toml" _mrd_line REGEX "^${key} *= *\"" ENCODING UTF-8 LIMIT_COUNT 1)
        string(REGEX REPLACE "^${key} *= *\"([^\"]*)\".*$" "\\1" _mrd_value "${_mrd_line}")
        if(_mrd_value STREQUAL "" OR _mrd_value STREQUAL _mrd_line)
            message(FATAL_ERROR "suite.toml: no ${key} = \"...\" line")
        endif()
        string(TOUPPER "${key}" _mrd_key)
        set(MRD_SUITE_${_mrd_key} "${_mrd_value}")
    endforeach()

    include(cmake/AESdk.cmake)
    add_subdirectory(aegl)
    include(cmake/MrdEffect.cmake)
    include(cmake/DepthModel.cmake)  # the Core ML depth network, compiled into <build>/plugins/Models (macOS)

    # Every effect = one manifest. gen.py runs at configure time; its outputs
    # land in the build tree (never committed). Editing a manifest re-triggers
    # configure via CMAKE_CONFIGURE_DEPENDS.
    file(GLOB MRD_EFFECT_MANIFESTS "${CMAKE_SOURCE_DIR}/effects/*/effect.toml")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                 "${CMAKE_SOURCE_DIR}/suite.toml"
                 "${CMAKE_SOURCE_DIR}/tools/gen.py"
                 ${MRD_EFFECT_MANIFESTS})

    foreach(manifest ${MRD_EFFECT_MANIFESTS})
        get_filename_component(fxdir "${manifest}" DIRECTORY)
        get_filename_component(slug "${fxdir}" NAME)
        set(gendir "${CMAKE_BINARY_DIR}/gen/${slug}")

        execute_process(
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/gen.py"
                    --suite "${CMAKE_SOURCE_DIR}/suite.toml"
                    --effect "${manifest}"
                    --out "${gendir}"
            RESULT_VARIABLE gen_rc
            OUTPUT_VARIABLE gen_out
            ERROR_VARIABLE gen_err)
        if(NOT gen_rc EQUAL 0)
            message(FATAL_ERROR "gen.py failed for ${slug}:\n${gen_out}\n${gen_err}")
        endif()

        include("${gendir}/effect.cmake")
        mrd_add_effect("${slug}" "${gendir}")
        list(APPEND MRD_PLUGIN_TARGETS "fx_${slug}")
    endforeach()

    if(APPLE AND MRD_INSTALL_DIR)
        get_filename_component(mrd_install_parent "${MRD_INSTALL_DIR}" DIRECTORY)
        if(IS_DIRECTORY "${mrd_install_parent}")
            # rsync -a (no --delete): replaces changed bundles, never removes other
            # plug-ins. A failed install (After Effects' Plug-ins folder is owned by root: the
            # folder must be created once and made writable, docs/getting-started.md) is reported,
            # not fatal: the bundles are in build/plugins either way.
            add_custom_target(mrd_install_plugins ALL
                COMMAND sh -c "mkdir -p '${MRD_INSTALL_DIR}' && rsync -a '${CMAKE_BINARY_DIR}/plugins/' '${MRD_INSTALL_DIR}/' || echo 'note: could not install into ${MRD_INSTALL_DIR} (not writable? see docs/getting-started.md); the plug-ins are in ${CMAKE_BINARY_DIR}/plugins'"
                COMMENT "Installing plug-ins into ${MRD_INSTALL_DIR}"
                VERBATIM)
            add_dependencies(mrd_install_plugins ${MRD_PLUGIN_TARGETS})
            # The depth AI model travels with the bundles: build/plugins/Models -> ${MRD_INSTALL_DIR}/Models (the rsync
            # above copies the whole folder), where the plug-ins look for it (next to the .plugin bundles).
            if(TARGET mrd_depth_model)
                add_dependencies(mrd_install_plugins mrd_depth_model)
            endif()
        else()
            message(STATUS "MRD_INSTALL_DIR parent not found; plug-ins are not auto-installed")
        endif()
    endif()
endif()

# Tests last: metal_smoke depends on effect kernel targets existing.
if(MRD_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
