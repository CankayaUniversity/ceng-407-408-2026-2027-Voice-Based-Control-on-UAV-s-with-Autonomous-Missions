# ============================================================================
# Tracking Module
# Object detection on live video (worker thread, frame hand-off, preprocessing, YOLO output decoding)
# ============================================================================

target_sources(${CMAKE_PROJECT_NAME}
    PRIVATE
        DetectionService.cc
        DetectionService.h
        DetectionTimingStats.cc
        DetectionTimingStats.h
        DetectionWorker.cc
        DetectionWorker.h
        FramePreprocessor.cc
        FramePreprocessor.h
        LatestFrameMailbox.cc
        LatestFrameMailbox.h
        LetterboxTransform.cc
        LetterboxTransform.h
        NonMaxSuppression.cc
        NonMaxSuppression.h
        ObjectDetectorInterface.h
        PixelFormatLayout.cc
        PixelFormatLayout.h
        TrackingModelResolver.cc
        TrackingModelResolver.h
        TrackingTypes.h
        YoloPostprocessor.cc
        YoloPostprocessor.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_compile_definitions(${CMAKE_PROJECT_NAME}
    PRIVATE
        QGC_TRACKING_SOURCE_MODEL_DIR="${CMAKE_SOURCE_DIR}/models/tracking"
)

# The ONNX Runtime library and OnnxRuntimeHelper are shared with the voice module, which links them whenever
# QGC_ENABLE_ONNXRUNTIME is ON (ADR-0016).
if(QGC_ENABLE_TRACKING_ONNX)
    target_sources(${CMAKE_PROJECT_NAME}
        PRIVATE
            OnnxYoloDetector.cc
            OnnxYoloDetector.h
    )
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE QGC_ENABLE_TRACKING_ONNX=1)
endif()
