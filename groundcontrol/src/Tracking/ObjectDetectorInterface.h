#pragma once

#include <QtCore/QSize>
#include <QtCore/QString>
#include <span>

#include "YoloPostprocessor.h"

/// \brief Abstract inference engine for object detection models.
///
/// Implementations only run the network; preprocessing and output decoding are engine independent. They are not
/// thread-safe and must be used from one thread at a time.
class ObjectDetectorInterface
{
    Q_DISABLE_COPY_MOVE(ObjectDetectorInterface)

public:
    struct Config
    {
        QString modelPath;
        int classCount = 0;   ///< Number of labels the model output must match
        int threadCount = 4;  ///< CPU threads used by one inference
        bool useGpu = false;  ///< Run on the GPU. Loading fails if that is not possible.
    };

    ObjectDetectorInterface() = default;
    virtual ~ObjectDetectorInterface() = default;

    /// Loads a model, replacing any loaded one. On failure returns false, sets errorString() and stays unloaded.
    virtual bool load(const Config& config) = 0;

    /// Releases the model and its memory.
    virtual void unload() = 0;

    virtual bool isLoaded() const = 0;

    /// True if the loaded model runs on the GPU.
    virtual bool usesGpu() const = 0;

    /// Image size the loaded model expects, empty if none is loaded.
    virtual QSize inputSize() const = 0;

    /// Runs the model on a planar RGB tensor shaped [1, 3, height, width].
    /// On success output stays valid until the next call to infer(), load() or unload(). On failure returns false and
    /// sets errorString().
    virtual bool infer(std::span<const float> input, YoloOutputView& output) = 0;

    /// Human-readable description of the last failure.
    virtual QString errorString() const = 0;
};
