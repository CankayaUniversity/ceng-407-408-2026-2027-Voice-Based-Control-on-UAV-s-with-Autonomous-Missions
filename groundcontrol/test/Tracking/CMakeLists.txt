# ============================================================================
# Tracking Unit Tests
# ============================================================================

target_sources(${CMAKE_PROJECT_NAME}
    PRIVATE
        BoxMotionFilterTest.cc
        BoxMotionFilterTest.h
        DetectionControllerTest.cc
        DetectionControllerTest.h
        DetectionListModelTest.cc
        DetectionListModelTest.h
        DetectionServiceTest.cc
        DetectionServiceTest.h
        FollowControlLawTest.cc
        FollowControlLawTest.h
        FollowRequestTest.cc
        FollowRequestTest.h
        FollowSimulation.cc
        FollowSimulation.h
        FollowVehicleTest.cc
        FollowVehicleTest.h
        FramePreprocessorTest.cc
        FramePreprocessorTest.h
        LatestFrameMailboxTest.cc
        LatestFrameMailboxTest.h
        LetterboxTransformTest.cc
        LetterboxTransformTest.h
        LinearAssignmentTest.cc
        LinearAssignmentTest.h
        NonMaxSuppressionTest.cc
        NonMaxSuppressionTest.h
        ObjectSelectionTest.cc
        ObjectSelectionTest.h
        ObjectTrackerTest.cc
        ObjectTrackerTest.h
        TargetFollowerTest.cc
        TargetFollowerTest.h
        TestVideoFrame.cc
        TestVideoFrame.h
        TrackingModelResolverTest.cc
        TrackingModelResolverTest.h
        YoloPostprocessorTest.cc
        YoloPostprocessorTest.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test(BoxMotionFilterTest LABELS Unit Utilities)
add_qgc_test(DetectionControllerTest LABELS Unit Utilities)
add_qgc_test(DetectionListModelTest LABELS Unit Utilities)
add_qgc_test(DetectionServiceTest LABELS Unit Utilities)
add_qgc_test(FollowControlLawTest LABELS Unit Utilities)
add_qgc_test(FollowRequestTest LABELS Unit Utilities)
add_qgc_test(FollowVehicleTest LABELS Integration Vehicle)
add_qgc_test(FramePreprocessorTest LABELS Unit Utilities)
add_qgc_test(LatestFrameMailboxTest LABELS Unit Utilities)
add_qgc_test(LetterboxTransformTest LABELS Unit Utilities)
add_qgc_test(LinearAssignmentTest LABELS Unit Utilities)
add_qgc_test(NonMaxSuppressionTest LABELS Unit Utilities)
add_qgc_test(ObjectSelectionTest LABELS Unit Utilities)
add_qgc_test(ObjectTrackerTest LABELS Unit Utilities)
add_qgc_test(TargetFollowerTest LABELS Unit Utilities)
add_qgc_test(TrackingModelResolverTest LABELS Unit Utilities)
add_qgc_test(YoloPostprocessorTest LABELS Unit Utilities)

if(QGC_ENABLE_TRACKING_ONNX)
    target_sources(${CMAKE_PROJECT_NAME}
        PRIVATE
            DetectionUITest.cc
            DetectionUITest.h
            OnnxYoloDetectorTest.cc
            OnnxYoloDetectorTest.h
            TestOnnxModel.cc
            TestOnnxModel.h
    )

    add_qgc_test(DetectionUITest LABELS Integration NoSanitizer TIMEOUT 180)
    add_qgc_test(OnnxYoloDetectorTest LABELS Unit Utilities)
else()
    target_sources(${CMAKE_PROJECT_NAME}
        PRIVATE
            DetectionDisabledUITest.cc
            DetectionDisabledUITest.h
    )

    add_qgc_test(DetectionDisabledUITest LABELS Integration NoSanitizer)
endif()
