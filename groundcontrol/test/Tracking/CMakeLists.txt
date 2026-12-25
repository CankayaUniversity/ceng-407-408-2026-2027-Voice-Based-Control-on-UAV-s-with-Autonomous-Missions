# ============================================================================
# Tracking Unit Tests
# ============================================================================

target_sources(${CMAKE_PROJECT_NAME}
    PRIVATE
        DetectionControllerTest.cc
        DetectionControllerTest.h
        DetectionListModelTest.cc
        DetectionListModelTest.h
        DetectionServiceTest.cc
        DetectionServiceTest.h
        FramePreprocessorTest.cc
        FramePreprocessorTest.h
        LatestFrameMailboxTest.cc
        LatestFrameMailboxTest.h
        LetterboxTransformTest.cc
        LetterboxTransformTest.h
        NonMaxSuppressionTest.cc
        NonMaxSuppressionTest.h
        TestVideoFrame.cc
        TestVideoFrame.h
        TrackingModelResolverTest.cc
        TrackingModelResolverTest.h
        YoloPostprocessorTest.cc
        YoloPostprocessorTest.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test(DetectionControllerTest LABELS Unit Utilities)
add_qgc_test(DetectionListModelTest LABELS Unit Utilities)
add_qgc_test(DetectionServiceTest LABELS Unit Utilities)
add_qgc_test(FramePreprocessorTest LABELS Unit Utilities)
add_qgc_test(LatestFrameMailboxTest LABELS Unit Utilities)
add_qgc_test(LetterboxTransformTest LABELS Unit Utilities)
add_qgc_test(NonMaxSuppressionTest LABELS Unit Utilities)
add_qgc_test(TrackingModelResolverTest LABELS Unit Utilities)
add_qgc_test(YoloPostprocessorTest LABELS Unit Utilities)

if(QGC_ENABLE_TRACKING_ONNX)
    target_sources(${CMAKE_PROJECT_NAME}
        PRIVATE
            DetectionUITest.cc
            DetectionUITest.h
            OnnxYoloDetectorTest.cc
            OnnxYoloDetectorTest.h
    )

    add_qgc_test(DetectionUITest LABELS Integration NoSanitizer TIMEOUT 180)
    add_qgc_test(OnnxYoloDetectorTest LABELS Unit Utilities)
endif()
