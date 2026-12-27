# ============================================================================
# Shared Whisper.cpp C++ Integration via CPM
# ============================================================================
# Exposes a single shared target: QGC::Whisper
# Preserves Vulkan GPU auto-detection, CPU SIMD/OpenMP/ccache flags, and
# warning suppression while removing the git submodule dependency.
# ============================================================================

include_guard(GLOBAL)

set(QGC_WHISPER_VERSION "1.9.5" CACHE INTERNAL "Pinned whisper.cpp version")

if(TARGET QGC::Whisper)
    return()
endif()

message(STATUS "QGC: Building whisper.cpp v${QGC_WHISPER_VERSION} STT engine via CPM")

set(_qgc_whisper_saved_build_shared "${BUILD_SHARED_LIBS}")
set(_qgc_whisper_saved_automoc "${CMAKE_AUTOMOC}")
set(_qgc_whisper_saved_autouic "${CMAKE_AUTOUIC}")
set(_qgc_whisper_saved_autorcc "${CMAKE_AUTORCC}")

set(BUILD_SHARED_LIBS OFF)
set(CMAKE_AUTOMOC OFF)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC OFF)

set(WHISPER_BUILD_TESTS OFF CACHE BOOL "Disable whisper.cpp tests" FORCE)
set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "Disable whisper.cpp examples" FORCE)
set(WHISPER_BUILD_SERVER OFF CACHE BOOL "Disable whisper.cpp server" FORCE)
set(WHISPER_ALL_WARNINGS OFF CACHE BOOL "Disable whisper.cpp warnings" FORCE)
set(WHISPER_FATAL_WARNINGS OFF CACHE BOOL "Disable whisper.cpp -Werror" FORCE)
set(WHISPER_CURL OFF CACHE BOOL "Disable whisper.cpp libcurl" FORCE)
set(WHISPER_SDL2 OFF CACHE BOOL "Disable whisper.cpp SDL2" FORCE)
set(GGML_ALL_WARNINGS OFF CACHE BOOL "Disable ggml warnings" FORCE)
set(GGML_FATAL_WARNINGS OFF CACHE BOOL "Disable ggml -Werror" FORCE)
set(GGML_OPENMP ON CACHE BOOL "Enable ggml OpenMP dependency" FORCE)
set(GGML_NATIVE OFF CACHE BOOL "Disable host-specific -march=native for portable builds" FORCE)
set(GGML_AVX_VNNI OFF CACHE BOOL "Disable ggml AVX-VNNI for portable builds" FORCE)
set(GGML_CCACHE ${QGC_USE_CACHE} CACHE BOOL "Use QGC ccache setting for ggml" FORCE)

find_package(Vulkan COMPONENTS glslc QUIET)
if(DEFINED ENV{VULKAN_SDK} AND NOT "$ENV{VULKAN_SDK}" STREQUAL "")
    find_package(SPIRV-Headers CONFIG QUIET HINTS "$ENV{VULKAN_SDK}")
else()
    find_package(SPIRV-Headers CONFIG QUIET)
endif()
if(Vulkan_FOUND AND SPIRV-Headers_FOUND)
    message(STATUS "QGC VoiceCommand: Vulkan and SPIRV-Headers found, enabling Vulkan GPU acceleration")
    set(GGML_VULKAN ON CACHE BOOL "Enable ggml Vulkan backend" FORCE)
    set(QGC_GGML_VULKAN_ENABLED ON CACHE INTERNAL "Whether ggml Vulkan backend is enabled")
else()
    message(STATUS "QGC VoiceCommand: Vulkan GPU backend disabled (install spirv-headers to enable Vulkan GPU)")
    set(GGML_VULKAN OFF CACHE BOOL "Enable ggml Vulkan backend" FORCE)
    set(QGC_GGML_VULKAN_ENABLED OFF CACHE INTERNAL "Whether ggml Vulkan backend is enabled")
endif()

CPMAddPackage(
    NAME whisper_cpp
    GITHUB_REPOSITORY ggml-org/whisper.cpp
    GIT_TAG "v${QGC_WHISPER_VERSION}"
    EXCLUDE_FROM_ALL YES
)

set(BUILD_SHARED_LIBS "${_qgc_whisper_saved_build_shared}")
set(CMAKE_AUTOMOC "${_qgc_whisper_saved_automoc}")
set(CMAKE_AUTOUIC "${_qgc_whisper_saved_autouic}")
set(CMAKE_AUTORCC "${_qgc_whisper_saved_autorcc}")

foreach(_whisper_target IN ITEMS whisper ggml ggml-base ggml-cpu ggml-vulkan)
    if(TARGET ${_whisper_target})
        qgc_disable_dependency_warnings(${_whisper_target})
    endif()
endforeach()

if(NOT TARGET whisper)
    message(FATAL_ERROR "QGC Whisper: whisper target was not created by CPMAddPackage")
endif()

set(QGC_WHISPER_SOURCE_DIR "${whisper_cpp_SOURCE_DIR}" CACHE INTERNAL "Resolved whisper.cpp source directory")

add_library(qgc_whisper INTERFACE)
target_link_libraries(qgc_whisper
    INTERFACE
        whisper
)
target_include_directories(qgc_whisper
    SYSTEM INTERFACE
        "${whisper_cpp_SOURCE_DIR}/include"
        "${whisper_cpp_SOURCE_DIR}/ggml/include"
)
add_library(QGC::Whisper ALIAS qgc_whisper)
