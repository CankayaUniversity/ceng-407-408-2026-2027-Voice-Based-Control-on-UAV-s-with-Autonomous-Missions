# ============================================================================
# Tracking Module
# Object detection on live video (letterbox geometry, YOLO output decoding, NMS)
# ============================================================================

target_sources(${CMAKE_PROJECT_NAME}
    PRIVATE
        LetterboxTransform.cc
        LetterboxTransform.h
        NonMaxSuppression.cc
        NonMaxSuppression.h
        TrackingTypes.h
        YoloPostprocessor.cc
        YoloPostprocessor.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
