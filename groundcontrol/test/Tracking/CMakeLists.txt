# ============================================================================
# Tracking Unit Tests
# ============================================================================

target_sources(${CMAKE_PROJECT_NAME}
    PRIVATE
        LetterboxTransformTest.cc
        LetterboxTransformTest.h
        NonMaxSuppressionTest.cc
        NonMaxSuppressionTest.h
        YoloPostprocessorTest.cc
        YoloPostprocessorTest.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test(LetterboxTransformTest LABELS Unit Utilities)
add_qgc_test(NonMaxSuppressionTest LABELS Unit Utilities)
add_qgc_test(YoloPostprocessorTest LABELS Unit Utilities)
