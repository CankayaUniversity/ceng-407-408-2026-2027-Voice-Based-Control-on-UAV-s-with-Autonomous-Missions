# ============================================================================
# Canonical Shared ONNX Runtime C++ Integration (ADR-0013, ADR-0016)
# ============================================================================
# Exposes a single shared IMPORTED target: QGC::OnnxRuntime
# Activated whenever QGC_ENABLE_ONNXRUNTIME is ON (via QGC_ENABLE_NLU_ONNX,
# QGC_ENABLE_STT_ONNX, or QGC_ENABLE_STT_VAD_ONNX).
#
# Usage:
#   include(QGCOnnxRuntime)
#   target_link_libraries(my_target PRIVATE QGC::OnnxRuntime)
#   qgc_deploy_onnxruntime_runtime(my_target)
# ============================================================================

include_guard(GLOBAL)

set(QGC_ONNXRUNTIME_VERSION "1.28.2" CACHE INTERNAL "Pinned ONNX Runtime version")

if(NOT QGC_ENABLE_ONNXRUNTIME)
    return()
endif()

if(TARGET QGC::OnnxRuntime)
    return()
endif()

function(_qgc_validate_onnxruntime_root _root_dir _out_include_dir _out_lib_dir)
    if(NOT EXISTS "${_root_dir}/include/onnxruntime_cxx_api.h")
        message(FATAL_ERROR "QGC OnnxRuntime: Missing include/onnxruntime_cxx_api.h under '${_root_dir}'")
    endif()
    if(NOT IS_DIRECTORY "${_root_dir}/lib")
        message(FATAL_ERROR "QGC OnnxRuntime: Missing lib/ directory under '${_root_dir}'")
    endif()
    set(${_out_include_dir} "${_root_dir}/include" PARENT_SCOPE)
    set(${_out_lib_dir} "${_root_dir}/lib" PARENT_SCOPE)
endfunction()

function(_qgc_resolve_onnxruntime_root _out_root_dir _out_include_dir _out_lib_dir)
    # 1. Explicit override root directory
    if(NOT "${QGC_ONNXRUNTIME_ROOT}" STREQUAL "")
        get_filename_component(_explicit_root "${QGC_ONNXRUNTIME_ROOT}" ABSOLUTE)
        _qgc_validate_onnxruntime_root("${_explicit_root}" _inc_dir _lib_dir)
        set(${_out_root_dir} "${_explicit_root}" PARENT_SCOPE)
        set(${_out_include_dir} "${_inc_dir}" PARENT_SCOPE)
        set(${_out_lib_dir} "${_lib_dir}" PARENT_SCOPE)
        message(STATUS "QGC OnnxRuntime: Using explicit QGC_ONNXRUNTIME_ROOT=${_explicit_root}")
        return()
    endif()

    # 2. System-only packager builds (QGC_SYSTEM_LIBS_ONLY)
    if(QGC_SYSTEM_LIBS_ONLY)
        find_package(onnxruntime CONFIG QUIET)
        if(TARGET onnxruntime::onnxruntime)
            get_target_property(_sys_inc onnxruntime::onnxruntime INTERFACE_INCLUDE_DIRECTORIES)
            get_target_property(_sys_loc onnxruntime::onnxruntime IMPORTED_LOCATION)
            if(NOT _sys_loc)
                get_target_property(_sys_loc onnxruntime::onnxruntime IMPORTED_LOCATION_RELEASE)
            endif()
            if(_sys_inc AND _sys_loc)
                get_filename_component(_sys_lib_dir "${_sys_loc}" DIRECTORY)
                get_filename_component(_sys_root_dir "${_sys_lib_dir}" DIRECTORY)
                set(${_out_root_dir} "${_sys_root_dir}" PARENT_SCOPE)
                set(${_out_include_dir} "${_sys_inc}" PARENT_SCOPE)
                set(${_out_lib_dir} "${_sys_lib_dir}" PARENT_SCOPE)
                message(STATUS "QGC OnnxRuntime: Found system onnxruntime::onnxruntime (${_sys_loc})")
                return()
            endif()
        endif()

        find_path(_sys_ort_inc NAMES onnxruntime_cxx_api.h PATH_SUFFIXES onnxruntime onnxruntime/core/session)
        find_library(_sys_ort_lib NAMES onnxruntime)
        if(_sys_ort_inc AND _sys_ort_lib)
            get_filename_component(_sys_lib_dir "${_sys_ort_lib}" DIRECTORY)
            get_filename_component(_sys_root_dir "${_sys_lib_dir}" DIRECTORY)
            set(${_out_root_dir} "${_sys_root_dir}" PARENT_SCOPE)
            set(${_out_include_dir} "${_sys_ort_inc}" PARENT_SCOPE)
            set(${_out_lib_dir} "${_sys_lib_dir}" PARENT_SCOPE)
            message(STATUS "QGC OnnxRuntime: Found system onnxruntime (${_sys_ort_lib})")
            return()
        endif()

        message(FATAL_ERROR "QGC OnnxRuntime: QGC_SYSTEM_LIBS_ONLY=ON but system onnxruntime was not found. "
            "Install onnxruntime dev package or set QGC_ONNXRUNTIME_ROOT.")
    endif()

    # 3. Pinned prebuilt ONNX Runtime v1.28.2 (aligned with sherpa-onnx for #170)
    set(_ort_base_url "https://github.com/csukuangfj/onnxruntime-libs/releases/download/v${QGC_ONNXRUNTIME_VERSION}")
    set(_ort_filename "")
    set(_ort_hash "")
    set(_ort_variant "")

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
            if(QGC_ONNXRUNTIME_ENABLE_GPU)
                set(_ort_variant "linux-x64-gpu-cuda12")
                set(_ort_filename "onnxruntime-linux-x64-gpu_cuda12-${QGC_ONNXRUNTIME_VERSION}-patched.zip")
                set(_ort_hash "SHA256=3417d0d4bf608e2532928eb1e8d6c9383b28ba449f0d02f0493e21501ab0bc74")
            else()
                set(_ort_variant "linux-x64-cpu")
                set(_ort_filename "onnxruntime-linux-x64-glibc2_17-Release-${QGC_ONNXRUNTIME_VERSION}.zip")
                set(_ort_hash "SHA256=c4f8994d56191d9d2c92a961b39fe790459f2c5d155f912b239506ea31359534")
            endif()
        elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
            set(_ort_variant "linux-aarch64-cpu")
            set(_ort_filename "onnxruntime-linux-aarch64-glibc2_17-Release-${QGC_ONNXRUNTIME_VERSION}.zip")
            set(_ort_hash "SHA256=28083273643f40fa6477ef9d53986fe216304710c4b1c743b217a4effd016339")
        else()
            message(FATAL_ERROR "QGC OnnxRuntime: Unsupported Linux processor '${CMAKE_SYSTEM_PROCESSOR}'. "
                "Set QGC_ONNXRUNTIME_ROOT manually.")
        endif()
    elseif(WIN32 AND NOT ANDROID)
        if(CMAKE_SIZEOF_VOID_P EQUAL 8)
            if(CMAKE_BUILD_TYPE STREQUAL "Debug")
                set(_ort_variant "win-x64-md-debug")
                set(_ort_filename "onnxruntime-win-x64-MD-Debug-${QGC_ONNXRUNTIME_VERSION}.tar.bz2")
                set(_ort_hash "SHA256=8afb2928ee97cac913be27d452c2a0898ffc13992c3c387e295e67ba0e297575")
            else()
                set(_ort_variant "win-x64-md-release")
                set(_ort_filename "onnxruntime-win-x64-MD-Release-${QGC_ONNXRUNTIME_VERSION}.tar.bz2")
                set(_ort_hash "SHA256=cdb3c68e317db991f85504e0f0ce5959528fba2c240b6c22e93366e80b3d2d58")
            endif()
        else()
            message(FATAL_ERROR "QGC OnnxRuntime: Unsupported Windows architecture (64-bit required). "
                "Set QGC_ONNXRUNTIME_ROOT manually.")
        endif()
    elseif(APPLE AND NOT IOS)
        list(LENGTH CMAKE_OSX_ARCHITECTURES _osx_arch_count)
        if(_osx_arch_count GREATER 1)
            set(_ort_variant "osx-universal2")
            set(_ort_filename "onnxruntime-osx-universal2-${QGC_ONNXRUNTIME_VERSION}.zip")
            set(_ort_hash "SHA256=b5033fb68b907fb31b80f9735f4d97270de5a1958f3234f5ffd09ee6ae0d0191")
        elseif(CMAKE_OSX_ARCHITECTURES STREQUAL "x86_64" OR (NOT CMAKE_OSX_ARCHITECTURES AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$"))
            set(_ort_variant "osx-x86_64")
            set(_ort_filename "onnxruntime-osx-x86_64-${QGC_ONNXRUNTIME_VERSION}.zip")
            set(_ort_hash "SHA256=cef42f2a4fca3b23dd16914ead36229adc7d5c119d563aaa12cc5d1e9177f93d")
        elseif(CMAKE_OSX_ARCHITECTURES STREQUAL "arm64" OR (NOT CMAKE_OSX_ARCHITECTURES AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$"))
            set(_ort_variant "osx-arm64")
            set(_ort_filename "onnxruntime-osx-arm64-${QGC_ONNXRUNTIME_VERSION}.zip")
            set(_ort_hash "SHA256=d9e5c0c79929e201f5b8eb095e6809a91ce78be9866a1bca0dfab7e20b40ae40")
        else()
            message(FATAL_ERROR "QGC OnnxRuntime: Unsupported macOS processor '${CMAKE_SYSTEM_PROCESSOR}'. "
                "Set QGC_ONNXRUNTIME_ROOT manually.")
        endif()
    else()
        message(FATAL_ERROR "QGC OnnxRuntime: Unsupported platform '${CMAKE_SYSTEM_NAME}' (${CMAKE_SYSTEM_PROCESSOR}). "
            "Set QGC_ONNXRUNTIME_ROOT manually.")
    endif()

    if(CPM_SOURCE_CACHE)
        set(_cache_base "${CPM_SOURCE_CACHE}/onnxruntime/v${QGC_ONNXRUNTIME_VERSION}")
    else()
        set(_cache_base "${CMAKE_BINARY_DIR}/_deps/onnxruntime-cache/v${QGC_ONNXRUNTIME_VERSION}")
    endif()

    set(_extract_dir "${_cache_base}/${_ort_variant}")
    set(_marker_file "${_extract_dir}/.qgc_extracted.stamp")

    if(NOT EXISTS "${_marker_file}")
        include(Download)
        qgc_resilient_download(
            FILENAME "${_ort_filename}"
            DESTINATION_DIR "${_cache_base}/downloads"
            RESULT_VAR _downloaded_archive
            URLS "${_ort_base_url}/${_ort_filename}"
            EXPECTED_HASH "${_ort_hash}"
            LOG_TAG "QGC OnnxRuntime"
            FAILURE_HINT "Prebuilt ONNX Runtime v${QGC_ONNXRUNTIME_VERSION} download failed. You can extract it manually and pass -DQGC_ONNXRUNTIME_ROOT=/path/to/onnxruntime."
        )

        file(REMOVE_RECURSE "${_extract_dir}")
        file(MAKE_DIRECTORY "${_extract_dir}")
        message(STATUS "QGC OnnxRuntime: Extracting ${_ort_filename} into ${_extract_dir}")
        file(ARCHIVE_EXTRACT
            INPUT "${_downloaded_archive}"
            DESTINATION "${_extract_dir}"
        )
        file(WRITE "${_marker_file}" "${QGC_ONNXRUNTIME_VERSION}\n")
    else()
        message(STATUS "QGC OnnxRuntime: Using cached ${_ort_variant} v${QGC_ONNXRUNTIME_VERSION}")
    endif()

    set(_resolved_root "")
    if(EXISTS "${_extract_dir}/include/onnxruntime_cxx_api.h")
        set(_resolved_root "${_extract_dir}")
    else()
        file(GLOB _header_candidates "${_extract_dir}/*/include/onnxruntime_cxx_api.h")
        if(_header_candidates)
            list(GET _header_candidates 0 _first_header)
            get_filename_component(_inc_parent "${_first_header}" DIRECTORY)
            get_filename_component(_resolved_root "${_inc_parent}" DIRECTORY)
        endif()
    endif()

    if(NOT _resolved_root)
        message(FATAL_ERROR "QGC OnnxRuntime: Could not locate include/onnxruntime_cxx_api.h inside '${_extract_dir}'")
    endif()

    _qgc_validate_onnxruntime_root("${_resolved_root}" _inc_dir _lib_dir)
    set(${_out_root_dir} "${_resolved_root}" PARENT_SCOPE)
    set(${_out_include_dir} "${_inc_dir}" PARENT_SCOPE)
    set(${_out_lib_dir} "${_lib_dir}" PARENT_SCOPE)
endfunction()

_qgc_resolve_onnxruntime_root(_ort_root_dir _ort_include_dir _ort_lib_dir)

set(QGC_ONNXRUNTIME_ROOT_DIR "${_ort_root_dir}" CACHE INTERNAL "Resolved ONNX Runtime root directory")
set(QGC_ONNXRUNTIME_INCLUDE_DIR "${_ort_include_dir}" CACHE INTERNAL "Resolved ONNX Runtime include directory")
set(QGC_ONNXRUNTIME_LIB_DIR "${_ort_lib_dir}" CACHE INTERNAL "Resolved ONNX Runtime library directory")

add_library(QGC::OnnxRuntime SHARED IMPORTED GLOBAL)

if(WIN32 AND NOT ANDROID)
    set(_ort_dll "${QGC_ONNXRUNTIME_LIB_DIR}/onnxruntime.dll")
    set(_ort_lib "${QGC_ONNXRUNTIME_LIB_DIR}/onnxruntime.lib")
    if(NOT EXISTS "${_ort_dll}" OR NOT EXISTS "${_ort_lib}")
        message(FATAL_ERROR "QGC OnnxRuntime: Expected onnxruntime.dll and onnxruntime.lib under '${QGC_ONNXRUNTIME_LIB_DIR}'")
    endif()
    set_target_properties(QGC::OnnxRuntime PROPERTIES
        IMPORTED_LOCATION "${_ort_dll}"
        IMPORTED_IMPLIB "${_ort_lib}"
        INTERFACE_INCLUDE_DIRECTORIES "${QGC_ONNXRUNTIME_INCLUDE_DIR}"
        INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${QGC_ONNXRUNTIME_INCLUDE_DIR}"
        SYSTEM TRUE
    )
else()
    find_library(_ort_so_path
        NAMES onnxruntime
        PATHS "${QGC_ONNXRUNTIME_LIB_DIR}"
        NO_DEFAULT_PATH
        NO_CMAKE_FIND_ROOT_PATH
    )
    if(NOT _ort_so_path)
        message(FATAL_ERROR "QGC OnnxRuntime: Could not find libonnxruntime.so under '${QGC_ONNXRUNTIME_LIB_DIR}'")
    endif()
    set_target_properties(QGC::OnnxRuntime PROPERTIES
        IMPORTED_LOCATION "${_ort_so_path}"
        INTERFACE_INCLUDE_DIRECTORIES "${QGC_ONNXRUNTIME_INCLUDE_DIR}"
        INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${QGC_ONNXRUNTIME_INCLUDE_DIR}"
        SYSTEM TRUE
    )
endif()

# Stages ONNX Runtime shared libraries next to target binary and installs them.
function(qgc_deploy_onnxruntime_runtime target)
    if(NOT TARGET "${target}")
        message(FATAL_ERROR "qgc_deploy_onnxruntime_runtime: '${target}' is not a valid target")
    endif()

    get_target_property(_already_deployed "${target}" _QGC_ONNXRUNTIME_DEPLOYED)
    if(_already_deployed)
        return()
    endif()
    set_target_properties(${target} PROPERTIES _QGC_ONNXRUNTIME_DEPLOYED TRUE)

    set(_stage_target "${target}_stage_onnxruntime")
    if(WIN32 AND NOT ANDROID)
        file(GLOB _ort_runtime_files LIST_DIRECTORIES false "${QGC_ONNXRUNTIME_LIB_DIR}/onnxruntime*.dll")
        if(_ort_runtime_files)
            add_custom_target(${_stage_target}
                COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${target}>"
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${_ort_runtime_files} "$<TARGET_FILE_DIR:${target}>"
                COMMENT "Staging ONNX Runtime DLLs for ${target}"
                VERBATIM
            )
            add_dependencies(${target} ${_stage_target})
            install(FILES ${_ort_runtime_files} DESTINATION "${CMAKE_INSTALL_BINDIR}")
        endif()
    elseif(APPLE AND NOT IOS)
        file(GLOB _ort_runtime_files LIST_DIRECTORIES false "${QGC_ONNXRUNTIME_LIB_DIR}/libonnxruntime*.dylib")
        if(_ort_runtime_files)
            add_custom_target(${_stage_target}
                COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${target}>"
                COMMAND cp -a ${_ort_runtime_files} "$<TARGET_FILE_DIR:${target}>/"
                COMMENT "Staging ONNX Runtime dylibs for ${target}"
                VERBATIM
            )
            add_dependencies(${target} ${_stage_target})
            set_property(TARGET ${target} APPEND PROPERTY BUILD_RPATH "@loader_path")
            set_property(TARGET ${target} APPEND PROPERTY INSTALL_RPATH "@loader_path")
            install(FILES ${_ort_runtime_files} DESTINATION "${CMAKE_INSTALL_LIBDIR}")
        endif()
    else()
        file(GLOB _ort_runtime_files LIST_DIRECTORIES false "${QGC_ONNXRUNTIME_LIB_DIR}/libonnxruntime*.so*")
        if(_ort_runtime_files)
            # Preserve symlinks (.so -> .so.1.x.y) using cp -af on Unix hosts
            add_custom_target(${_stage_target}
                COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${target}>"
                COMMAND cp -af ${_ort_runtime_files} "$<TARGET_FILE_DIR:${target}>/"
                COMMENT "Staging ONNX Runtime shared libraries for ${target}"
                VERBATIM
            )
            add_dependencies(${target} ${_stage_target})
            set_property(TARGET ${target} APPEND PROPERTY BUILD_RPATH "$ORIGIN")
            set_property(TARGET ${target} APPEND PROPERTY INSTALL_RPATH "$ORIGIN")
            install(FILES ${_ort_runtime_files} DESTINATION "${CMAKE_INSTALL_LIBDIR}")
        endif()
    endif()
endfunction()
