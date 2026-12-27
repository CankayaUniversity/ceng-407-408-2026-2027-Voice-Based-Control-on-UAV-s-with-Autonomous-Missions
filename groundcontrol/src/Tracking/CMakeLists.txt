# ============================================================================
# Tracking Module
# Object detection and numbering on live video (worker thread, frame hand-off, preprocessing, YOLO output decoding,
# tracking, selection, following the selected object)
# ============================================================================

target_sources(${CMAKE_PROJECT_NAME}
    PRIVATE
        BoxMotionFilter.cc
        BoxMotionFilter.h
        DetectionController.cc
        DetectionController.h
        DetectionListModel.cc
        DetectionListModel.h
        DetectionService.cc
        DetectionService.h
        DetectionTimingStats.cc
        DetectionTimingStats.h
        DetectionWorker.cc
        DetectionWorker.h
        FollowControlLaw.cc
        FollowControlLaw.h
        FollowParameters.h
        FollowRequest.cc
        FollowRequest.h
        FollowVehicle.cc
        FollowVehicle.h
        FollowVehicleInterface.h
        FramePreprocessor.cc
        FramePreprocessor.h
        LatestFrameMailbox.cc
        LatestFrameMailbox.h
        LetterboxTransform.cc
        LetterboxTransform.h
        LinearAssignment.cc
        LinearAssignment.h
        NonMaxSuppression.cc
        NonMaxSuppression.h
        ObjectDetectorInterface.h
        ObjectSelection.cc
        ObjectSelection.h
        ObjectTracker.cc
        ObjectTracker.h
        PixelFormatLayout.cc
        PixelFormatLayout.h
        TargetFollower.cc
        TargetFollower.h
        TrackingModelResolver.cc
        TrackingModelResolver.h
        TrackingParameters.h
        TrackingTypes.h
        YoloPostprocessor.cc
        YoloPostprocessor.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_compile_definitions(${CMAKE_PROJECT_NAME}
    PRIVATE
        QGC_TRACKING_SOURCE_MODEL_DIR="${CMAKE_SOURCE_DIR}/models/tracking"
)

# Loaded by URL from the Fly View, and only if DetectionController.supported is true
qt_add_library(TrackingModule STATIC)

qt_add_qml_module(TrackingModule
    URI QGroundControl.Tracking
    VERSION 1.0
    RESOURCE_PREFIX /qml
    QML_FILES
        DetectedObjectsPanel.qml
        DetectionBadge.qml
        DetectionCard.qml
        DetectionOverlay.qml
        DetectionToggleButton.qml
        FollowConfirmDialog.qml
        FollowNotices.qml
        FollowStatusCard.qml
    NO_PLUGIN
)

target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE TrackingModule)

# The ONNX Runtime library and OnnxRuntimeHelper are shared with the voice module, which links them whenever
# QGC_ENABLE_ONNXRUNTIME is ON (ADR-0016).
if(QGC_ENABLE_TRACKING_ONNX)
    target_sources(${CMAKE_PROJECT_NAME}
        PRIVATE
            OnnxYoloDetector.cc
            OnnxYoloDetector.h
    )
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE QGC_ENABLE_TRACKING_ONNX=1)
    if(QGC_ONNXRUNTIME_ENABLE_GPU)
        # Try the GPU first. Detection continues on the CPU if the GPU or its libraries are missing.
        target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE QGC_ENABLE_TRACKING_GPU=1)
    endif()
endif()
