# The Core ML network of the depth engine's neural backend (aegl/src/depth_coreml.mm): Depth Anything V2 Small, Apple's
# Core ML build (Apache-2.0; THIRD_PARTY_NOTICES.md). The 50 MB model is NOT embedded in the plug-ins. It is compiled once
# (`xcrun coremlcompiler compile`: .mlpackage -> .mlmodelc, ~0.3 s) into <build>/plugins/Models, next to the .plugin bundles,
# where the plug-ins look for it (<folder holding the .plugin>/Models/), and the install step below copies that folder along
# with the bundles: ${MRD_INSTALL_DIR}/Models. A MeridianModel.sha256 manifest (shasum -a 256 of every file) is written into
# the .mlmodelc; the plug-ins refuse a folder that does not match it (a damaged model.mil crashes Core ML's loader).
#
# Where the source package is looked for (the first folder that has DepthAnythingV2SmallF16.mlpackage, or an already compiled
# DepthAnythingV2SmallF16.mlmodelc):
#   -DMRD_DEPTH_MODEL_DIR=<folder>   (cache variable)
#   <source>/models                  (untracked: models/ is not in git)
#   <main checkout>/models           (for a git worktree: the checkout that owns the .git directory)
# With none of them the build goes on without it: the plug-ins' Estimated (AI) option then falls back to the classical
# estimator and says so. tools/fetch_depth_model.sh documents where the model comes from and installs it by hand.
set(MRD_DEPTH_MODEL_DIR "" CACHE PATH
    "Folder with DepthAnythingV2SmallF16.mlpackage (or the compiled .mlmodelc) for the neural depth backend; empty = <source>/models, then the main checkout's models/")
set(MRD_DEPTH_MODEL_NAME "DepthAnythingV2SmallF16")
set(MRD_DEPTH_MODELS_BUILD_DIR "${CMAKE_BINARY_DIR}/plugins/Models")
set(MRD_DEPTH_MODEL_BUILT OFF)

if(APPLE)
    set(_mrd_model_dirs "${MRD_DEPTH_MODEL_DIR}" "${CMAKE_SOURCE_DIR}/models")
    execute_process(COMMAND git -C "${CMAKE_SOURCE_DIR}" rev-parse --path-format=absolute --git-common-dir
                    OUTPUT_VARIABLE _mrd_gcd OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE _mrd_gcd_rc ERROR_QUIET)
    if(_mrd_gcd_rc EQUAL 0 AND _mrd_gcd)
        get_filename_component(_mrd_main "${_mrd_gcd}" DIRECTORY)
        list(APPEND _mrd_model_dirs "${_mrd_main}/models")
    endif()
    set(_mrd_pkg "")
    set(_mrd_compiled "")
    foreach(_d IN LISTS _mrd_model_dirs)
        if(NOT _d)
            continue()
        endif()
        if(IS_DIRECTORY "${_d}/${MRD_DEPTH_MODEL_NAME}.mlpackage")
            set(_mrd_pkg "${_d}/${MRD_DEPTH_MODEL_NAME}.mlpackage")
            break()
        elseif(IS_DIRECTORY "${_d}/${MRD_DEPTH_MODEL_NAME}.mlmodelc")
            set(_mrd_compiled "${_d}/${MRD_DEPTH_MODEL_NAME}.mlmodelc")
            break()
        endif()
    endforeach()

    set(_mrd_out "${MRD_DEPTH_MODELS_BUILD_DIR}/${MRD_DEPTH_MODEL_NAME}.mlmodelc")
    if(_mrd_pkg)
        file(GLOB_RECURSE _mrd_pkg_files "${_mrd_pkg}/*")
        # A failed compile (no full Xcode selected, say) is reported, not fatal: the effects fall back.
        add_custom_command(
            OUTPUT "${_mrd_out}/coremldata.bin" "${_mrd_out}/MeridianModel.sha256"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${MRD_DEPTH_MODELS_BUILD_DIR}"
            COMMAND sh -c "xcrun coremlcompiler compile '${_mrd_pkg}' '${MRD_DEPTH_MODELS_BUILD_DIR}' >/dev/null || echo 'note: coremlcompiler failed; the depth AI model was not built (set DEVELOPER_DIR to a full Xcode)'"
            COMMAND sh -c "cd '${_mrd_out}' 2>/dev/null && find . -type f ! -name MeridianModel.sha256 | LC_ALL=C sort | xargs shasum -a 256 > MeridianModel.sha256 || true"
            DEPENDS ${_mrd_pkg_files}
            COMMENT "Compiling the depth AI model ${MRD_DEPTH_MODEL_NAME}.mlpackage"
            VERBATIM)
        add_custom_target(mrd_depth_model ALL DEPENDS "${_mrd_out}/coremldata.bin")
        set(MRD_DEPTH_MODEL_BUILT ON)
        message(STATUS "Depth AI model: ${_mrd_pkg} -> ${_mrd_out}")
    elseif(_mrd_compiled)
        add_custom_command(
            OUTPUT "${_mrd_out}/coremldata.bin" "${_mrd_out}/MeridianModel.sha256"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${MRD_DEPTH_MODELS_BUILD_DIR}"
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${_mrd_compiled}" "${_mrd_out}"
            COMMAND sh -c "cd '${_mrd_out}' 2>/dev/null && find . -type f ! -name MeridianModel.sha256 | LC_ALL=C sort | xargs shasum -a 256 > MeridianModel.sha256 || true"
            DEPENDS "${_mrd_compiled}/coremldata.bin"
            COMMENT "Copying the compiled depth AI model"
            VERBATIM)
        add_custom_target(mrd_depth_model ALL DEPENDS "${_mrd_out}/coremldata.bin")
        set(MRD_DEPTH_MODEL_BUILT ON)
        message(STATUS "Depth AI model: ${_mrd_compiled} -> ${_mrd_out}")
    else()
        message(STATUS "Depth AI model not found (looked in: ${_mrd_model_dirs}); Estimated (AI) falls back to Classic. See tools/fetch_depth_model.sh")
    endif()
endif()
