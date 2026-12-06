# ============================================================================
# Shared Sherpa-ONNX C++ Integration Reusing QGC::OnnxRuntime (ADR-0016, ADR-0017)
# ============================================================================
# Exposes a single shared target: QGC::SherpaOnnx
# Activated when QGC_ENABLE_STT_ONNX is ON. Reuses QGC_ONNXRUNTIME_INCLUDE_DIR
# and QGC_ONNXRUNTIME_LIB_DIR resolved by QGCOnnxRuntime.cmake so sherpa-onnx
# never downloads or bundles a duplicate ONNX Runtime library.
# ============================================================================

include_guard(GLOBAL)

set(QGC_SHERPA_ONNX_VERSION "2.0.3" CACHE INTERNAL "Pinned sherpa-onnx version")

if(NOT QGC_ENABLE_STT_ONNX)
    return()
endif()

if(TARGET QGC::SherpaOnnx)
    return()
endif()

include(QGCOnnxRuntime)

# Direct sherpa-onnx's cmake/onnxruntime.cmake to our already-resolved QGC::OnnxRuntime
set(ENV{SHERPA_ONNXRUNTIME_INCLUDE_DIR} "${QGC_ONNXRUNTIME_INCLUDE_DIR}")
set(ENV{SHERPA_ONNXRUNTIME_LIB_DIR} "${QGC_ONNXRUNTIME_LIB_DIR}")

set(_qgc_sherpa_saved_build_shared "${BUILD_SHARED_LIBS}")
set(BUILD_SHARED_LIBS OFF)

set(SHERPA_ONNX_USE_PRE_INSTALLED_ONNXRUNTIME_IF_AVAILABLE ON CACHE BOOL "Use QGC::OnnxRuntime" FORCE)
set(SHERPA_ONNX_ENABLE_C_API ON CACHE BOOL "Enable sherpa-onnx C/C++ API" FORCE)
set(SHERPA_ONNX_ENABLE_PYTHON OFF CACHE BOOL "Disable sherpa-onnx Python bindings" FORCE)
set(SHERPA_ONNX_ENABLE_TESTS OFF CACHE BOOL "Disable sherpa-onnx tests" FORCE)
set(SHERPA_ONNX_ENABLE_CHECK OFF CACHE BOOL "Disable sherpa-onnx runtime checks" FORCE)
set(SHERPA_ONNX_ENABLE_PORTAUDIO OFF CACHE BOOL "Disable sherpa-onnx PortAudio" FORCE)
set(SHERPA_ONNX_ENABLE_JNI OFF CACHE BOOL "Disable sherpa-onnx JNI" FORCE)
set(SHERPA_ONNX_ENABLE_WEBSOCKET OFF CACHE BOOL "Disable sherpa-onnx websocket" FORCE)
set(SHERPA_ONNX_ENABLE_BINARY OFF CACHE BOOL "Disable sherpa-onnx CLI binaries" FORCE)
set(SHERPA_ONNX_BUILD_C_API_EXAMPLES OFF CACHE BOOL "Disable sherpa-onnx C API examples" FORCE)
set(SHERPA_ONNX_ENABLE_TTS OFF CACHE BOOL "Disable sherpa-onnx TTS" FORCE)
set(SHERPA_ONNX_ENABLE_SPEAKER_DIARIZATION OFF CACHE BOOL "Disable sherpa-onnx speaker diarization" FORCE)
set(SHERPA_ONNX_LINK_LIBSTDCPP_STATICALLY OFF CACHE BOOL "Link libstdc++ dynamically to match Qt/QGC" FORCE)
set(SHERPA_ONNX_USE_STATIC_CRT OFF CACHE BOOL "Use dynamic MSVC CRT (/MD) to match Qt/QGC" FORCE)
set(SHERPA_ONNX_ENABLE_DIRECTML OFF CACHE BOOL "Disable sherpa-onnx DirectML download" FORCE)
set(SHERPA_ONNX_ENABLE_SANITIZER OFF CACHE BOOL "Disable sherpa-onnx sanitizers" FORCE)
set(EIGEN_BUILD_TESTING OFF CACHE BOOL "Disable Eigen tests" FORCE)
set(JSON_BuildTests OFF CACHE BOOL "Disable nlohmann_json tests" FORCE)
if(QGC_ONNXRUNTIME_ENABLE_GPU)
    set(SHERPA_ONNX_ENABLE_GPU ON CACHE BOOL "Enable sherpa-onnx GPU support" FORCE)
else()
    set(SHERPA_ONNX_ENABLE_GPU OFF CACHE BOOL "Disable sherpa-onnx GPU download" FORCE)
endif()

CPMAddPackage(
    NAME sherpa-onnx
    GITHUB_REPOSITORY k2-fsa/sherpa-onnx
    GIT_TAG "v${QGC_SHERPA_ONNX_VERSION}"
    DOWNLOAD_ONLY YES
)

# Prevent sherpa-onnx's clang-tidy 'check' target from colliding with QGC's CTest 'check' target
set(_sherpa_csrc_cmake "${sherpa-onnx_SOURCE_DIR}/sherpa-onnx/csrc/CMakeLists.txt")
if(EXISTS "${_sherpa_csrc_cmake}")
    file(READ "${_sherpa_csrc_cmake}" _sherpa_csrc_content)
    string(FIND "${_sherpa_csrc_content}" "if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)\nadd_custom_target(check" _sherpa_check_patched)
    if(_sherpa_check_patched EQUAL -1)
        string(REPLACE
            "add_custom_target(check DEPENDS clang-tidy-check)"
            "if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)\nadd_custom_target(check DEPENDS clang-tidy-check)\nendif()"
            _sherpa_csrc_updated
            "${_sherpa_csrc_content}"
        )
        if(NOT _sherpa_csrc_updated STREQUAL _sherpa_csrc_content)
            file(WRITE "${_sherpa_csrc_cmake}" "${_sherpa_csrc_updated}")
        endif()
    endif()
endif()

set(_qgc_sherpa_saved_cxx_standard "${CMAKE_CXX_STANDARD}")
set(_qgc_sherpa_saved_automoc "${CMAKE_AUTOMOC}")
set(_qgc_sherpa_saved_autouic "${CMAKE_AUTOUIC}")
set(_qgc_sherpa_saved_autorcc "${CMAKE_AUTORCC}")
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC OFF)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC OFF)

add_subdirectory("${sherpa-onnx_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/_deps/sherpa-onnx-build" EXCLUDE_FROM_ALL)

set(CMAKE_CXX_STANDARD "${_qgc_sherpa_saved_cxx_standard}")
set(CMAKE_AUTOMOC "${_qgc_sherpa_saved_automoc}")
set(CMAKE_AUTOUIC "${_qgc_sherpa_saved_autouic}")
set(CMAKE_AUTORCC "${_qgc_sherpa_saved_autorcc}")
set(BUILD_SHARED_LIBS "${_qgc_sherpa_saved_build_shared}")
if(QGC_BUILD_TESTING)
    # Eigen's cmake_dependent_option(BUILD_TESTING ... "PROJECT_IS_TOP_LEVEL" OFF)
    # overwrites BUILD_TESTING in CMakeCache.txt to INTERNAL=OFF; restore it for CTest.
    set(BUILD_TESTING ON CACHE BOOL "Build the testing tree." FORCE)
endif()

foreach(_sherpa_target IN ITEMS
    sherpa-onnx-core
    sherpa-onnx-c-api
    sherpa-onnx-cxx-api
    kaldi-native-fbank-core
    kaldi-decoder-core
    ssentencepiece_core
    sherpa-onnx-kaldifst-core
    sherpa-onnx-fst
    sherpa-onnx-fstfar
    fst
    fstfar
    kissfft
    utf8proc
    kaldi_native_io_core
    kaldi-native-io-core
    kaldi_hmm_gmm_core
)
    if(TARGET ${_sherpa_target})
        qgc_disable_dependency_warnings(${_sherpa_target})
    endif()
endforeach()

if(NOT TARGET sherpa-onnx-cxx-api)
    message(FATAL_ERROR "QGC SherpaOnnx: sherpa-onnx-cxx-api target was not created")
endif()

add_library(qgc_sherpa_onnx INTERFACE)
target_link_libraries(qgc_sherpa_onnx
    INTERFACE
        sherpa-onnx-cxx-api
        QGC::OnnxRuntime
)
target_include_directories(qgc_sherpa_onnx
    SYSTEM INTERFACE
        "${sherpa-onnx_SOURCE_DIR}"
)
add_library(QGC::SherpaOnnx ALIAS qgc_sherpa_onnx)
