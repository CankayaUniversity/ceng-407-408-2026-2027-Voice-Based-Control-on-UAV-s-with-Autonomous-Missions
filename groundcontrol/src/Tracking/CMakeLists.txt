# ============================================================================
# Tracking Module
# Object detection on live video (frame hand-off, preprocessing, YOLO output decoding)
# ============================================================================

target_sources(${CMAKE_PROJECT_NAME}
    PRIVATE
        FramePreprocessor.cc
        FramePreprocessor.h
        LatestFrameMailbox.cc
        LatestFrameMailbox.h
        LetterboxTransform.cc
        LetterboxTransform.h
        NonMaxSuppression.cc
        NonMaxSuppression.h
        PixelFormatLayout.cc
        PixelFormatLayout.h
        TrackingTypes.h
        YoloPostprocessor.cc
        YoloPostprocessor.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
