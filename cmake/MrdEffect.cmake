# mrd_add_effect(<slug> <gendir>) — one call builds one effect plugin.
# Consumes variables set by the generated ${gendir}/effect.cmake:
#   MRD_FX_BINARY, MRD_FX_GPU_METAL, MRD_FX_GPU_CUDA, MRD_FX_GPU_DIRECTX, MRD_FX_DEPTH_AI

function(mrd_add_effect SLUG GENDIR)
    set(fxdir "${CMAKE_SOURCE_DIR}/effects/${SLUG}")
    set(target "fx_${SLUG}")

    set(sources
        "${GENDIR}/registration.cpp"
        "${fxdir}/render.cpp")

    # Effects with an Analyze button (manifest `analysis = true`) keep their button / analysis glue here.
    if(EXISTS "${fxdir}/analysis.cpp")
        list(APPEND sources "${fxdir}/analysis.cpp")
    endif()

    # Linux verification builds compile the GPU glue too (gpu.cpp against the
    # embedded kernel sources); the mock host runs it on OpenCL (tests/host).
    set(use_metal FALSE)
    if((APPLE OR MRD_LINUX_VERIFY) AND MRD_FX_GPU_METAL)
        set(use_metal TRUE)
        list(APPEND sources "${fxdir}/gpu.cpp")
    endif()

    if(MRD_LINUX_VERIFY)
        # One object set, two consumers: the .so (compile/link check) and the
        # mock-host test executable (tests/CMakeLists.txt: mrd_add_fxtest).
        add_library(${target}_obj OBJECT ${sources})
        set(obj_target ${target}_obj)
        add_library(${target} MODULE $<TARGET_OBJECTS:${target}_obj>)
        target_link_libraries(${obj_target} PRIVATE mrd_aegl mrd_core)
        target_link_libraries(${target} PRIVATE mrd_aegl mrd_core)
        target_link_options(${target} PRIVATE "-Wl,--no-undefined")
    else()
        add_library(${target} MODULE ${sources})
        set(obj_target ${target})
        target_link_libraries(${target} PRIVATE mrd_aegl mrd_core)
    endif()
    # An effect with an Estimated (AI) depth source (manifest `depth_ai_item`) is the only kind that references the Core ML
    # network (aegl/src/depth_coreml.mm), so it alone links CoreML / CoreVideo.
    if(APPLE AND MRD_FX_DEPTH_AI)
        target_link_libraries(${target} PRIVATE "-framework CoreML" "-framework CoreVideo")
    endif()
    target_include_directories(${obj_target} PRIVATE "${GENDIR}" "${fxdir}")
    target_compile_options(${obj_target} PRIVATE
        $<$<CXX_COMPILER_ID:AppleClang,Clang>:-Wall -Wextra>
        $<$<CXX_COMPILER_ID:MSVC>:/W4>)

    if(use_metal)
        target_compile_definitions(${obj_target} PRIVATE MRD_HAS_METAL=1)

        # Kernel single-source -> preprocessed Metal -> embedded C string.
        # Replicates the sample's Xcode script phase (clang -E + CreateCString.py).
        set(kernel "${fxdir}/kernels/${SLUG}.kernel")
        set(kernel_i "${GENDIR}/${SLUG}_metal.i")
        set(kernel_h "${GENDIR}/kernels_metal.h")
        file(GLOB shared_kernel_headers "${CMAKE_SOURCE_DIR}/core/kernels/*.h")
        add_custom_command(
            OUTPUT "${kernel_h}"
            COMMAND "${CMAKE_C_COMPILER}" -E -P -x c
                    -DGF_DEVICE_TARGET_METAL=1
                    -I "${MRD_AE_SDK}/GPUUtils"
                    -I "${MRD_BOOST_INCLUDE}"
                    -I "${MRD_METAL_STUBS}"
                    -I "${CMAKE_SOURCE_DIR}/core/kernels"
                    "${kernel}" -o "${kernel_i}"
            COMMAND "${Python3_EXECUTABLE}" "${MRD_AE_SDK}/GPUUtils/CreateCString.py"
                    -i "${kernel_i}" -o "${kernel_h}" --name kMrdMetalSource
            DEPENDS "${kernel}" ${shared_kernel_headers}
            COMMENT "Preprocess+embed Metal kernel for ${SLUG}"
            VERBATIM)
        set(kernel_deps "${kernel_h}")

        if(MRD_LINUX_VERIFY)
            # Same single-source kernel, OpenCL expansion -> kMrdOpenCLSource,
            # consumed only by the mock-host rig (POCL CPU device).
            set(kernel_cl_i "${GENDIR}/${SLUG}_opencl.i")
            set(kernel_cl_h "${GENDIR}/kernels_opencl.h")
            add_custom_command(
                OUTPUT "${kernel_cl_h}"
                COMMAND "${CMAKE_C_COMPILER}" -E -P -x c
                        -DGF_DEVICE_TARGET_OPENCL=1
                        -I "${MRD_AE_SDK}/GPUUtils"
                        -I "${MRD_BOOST_INCLUDE}"
                        -I "${CMAKE_SOURCE_DIR}/core/kernels"
                        "${kernel}" -o "${kernel_cl_i}"
                COMMAND "${Python3_EXECUTABLE}" "${MRD_AE_SDK}/GPUUtils/CreateCString.py"
                        -i "${kernel_cl_i}" -o "${kernel_cl_h}" --name kMrdOpenCLSource
                DEPENDS "${kernel}" ${shared_kernel_headers}
                COMMENT "Preprocess+embed OpenCL kernel for ${SLUG}"
                VERBATIM)
            list(APPEND kernel_deps "${kernel_cl_h}")
        endif()

        add_custom_target(${target}_kernels DEPENDS ${kernel_deps})
        add_dependencies(${obj_target} ${target}_kernels)
    else()
        target_compile_definitions(${obj_target} PRIVATE MRD_HAS_METAL=0)
    endif()

    if(MRD_LINUX_VERIFY)
        # Registered for the mock-host rig (tests/CMakeLists.txt).
        set_property(GLOBAL APPEND PROPERTY MRD_FXTEST_EFFECTS "${SLUG}|${GENDIR}|${use_metal}")
        set_target_properties(${target} PROPERTIES
            OUTPUT_NAME "${MRD_FX_BINARY}"
            PREFIX ""
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins")
    elseif(APPLE)
        # Registered for the Metal mock-host rig (tests/CMakeLists.txt, MRD_METAL_RIG).
        set_property(GLOBAL APPEND PROPERTY MRD_FXTEST_EFFECTS "${SLUG}|${GENDIR}|${use_metal}")
        # Bundle identifier: the publisher prefix plus the match name without the suite prefix (root CMakeLists.txt).
        string(REGEX REPLACE "^${MRD_SUITE_PREFIX}_" "" bundle_id_name "${MRD_FX_BINARY}")
        set(bundle_id "${MRD_BUNDLE_ID_PREFIX}.${bundle_id_name}")
        if(NOT bundle_id MATCHES "^[A-Za-z0-9.-]+$")
            message(FATAL_ERROR "${SLUG}: bundle identifier '${bundle_id}' may only use letters, digits, '-' and '.'")
        endif()
        set_target_properties(${target} PROPERTIES
            BUNDLE TRUE
            BUNDLE_EXTENSION "plugin"
            OUTPUT_NAME "${MRD_FX_BINARY}"
            MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/cmake/Info.plist.in"
            MACOSX_BUNDLE_BUNDLE_NAME "${MRD_FX_BINARY}"
            MACOSX_BUNDLE_GUI_IDENTIFIER "${bundle_id}"
            MACOSX_BUNDLE_COPYRIGHT "${MRD_SUITE_COPYRIGHT}"
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins")

        # PiPL: Rez the generated .r straight into the bundle's Resources.
        # AEConfig.h defines AE_OS_MAC under Rez automatically (verified).
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory
                    "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources"
            COMMAND "${MRD_REZ}"
                    -o "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/${MRD_FX_BINARY}.rsrc"
                    -useDF
                    -i "${MRD_AE_SDK}/Headers"
                    -i "${MRD_AE_SDK}/Resources"
                    -i "${MRD_AE_SDK}/Util"
                    "${GENDIR}/pipl.r"
            COMMENT "Rez PiPL for ${SLUG}"
            VERBATIM)
    elseif(WIN32)
        # --------------------------------------------------------------
        # UNTESTED until the Windows rig exists (BACKLOG INF-08 / RISKS R2).
        # Mirrors the SDK sample: cl /EP preprocess -> PiPLtool -> .rcp -> .rc.
        # CUDA/DirectX kernel steps intentionally absent until INF-08.
        # --------------------------------------------------------------
        set_target_properties(${target} PROPERTIES
            SUFFIX ".aex"
            OUTPUT_NAME "${MRD_FX_BINARY}"
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins"
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins")

        set(pipl_rr "${GENDIR}/${SLUG}.rr")
        set(pipl_rcp "${GENDIR}/${SLUG}.rcp")
        set(pipl_rc "${GENDIR}/${SLUG}_pipl.rc")
        file(WRITE "${pipl_rc}" "#include \"${SLUG}.rcp\"\n")
        add_custom_command(
            OUTPUT "${pipl_rcp}"
            COMMAND "${CMAKE_C_COMPILER}" /I "${MRD_AE_SDK}/Headers" /I "${MRD_AE_SDK}/Resources"
                    /EP "${GENDIR}/pipl.r" > "${pipl_rr}"
            COMMAND "${MRD_PIPLTOOL}" "${pipl_rr}" "${pipl_rcp}"
            DEPENDS "${GENDIR}/pipl.r"
            COMMENT "PiPLtool for ${SLUG}"
            VERBATIM)
        target_sources(${target} PRIVATE "${pipl_rc}")
        set_source_files_properties("${pipl_rc}" PROPERTIES OBJECT_DEPENDS "${pipl_rcp}")
        target_compile_definitions(${target} PRIVATE MSWindows WIN32 _WINDOWS)
    endif()
endfunction()
