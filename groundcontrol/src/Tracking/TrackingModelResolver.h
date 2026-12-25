#pragma once

#include <QtCore/QString>
#include <QtCore/QStringList>

/// \brief An object detection model on disk together with its class names.
struct TrackingModel
{
    QString modelPath;   ///< Absolute path of the .onnx file
    QStringList labels;  ///< Class names, indexed by Detection::classId
};

/// \brief Finds the object detection model and its label list on disk.
///
/// A model is a "<name>.onnx" file with a "<name>.labels.txt" file next to it that holds one class name per line.
class TrackingModelResolver
{
public:
    TrackingModelResolver() = delete;

    /// Existing or not, the directories to search in priority order:
    ///   1. QGC_TRACKING_MODEL_DIR environment variable
    ///   2. models/tracking next to the executable or in one of its parent directories
    ///   3. models/tracking in the source tree this binary was built from
    ///   4. models/tracking in the application data directory
    static QStringList searchDirectories();

    /// Loads the first model, by file name, of the first directory that contains one.
    /// Returns false and describes the problem in errorString if there is none or its label list is unusable. In the
    /// second case model.modelPath is set: a broken model is reported instead of being skipped in favor of a directory
    /// with lower priority.
    static bool resolve(const QStringList& directories, TrackingModel& model, QString& errorString);

private:
    static bool _readLabels(const QString& labelsPath, QStringList& labels, QString& errorString);
};
