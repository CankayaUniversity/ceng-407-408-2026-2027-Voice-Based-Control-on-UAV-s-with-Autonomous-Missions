#include "TrackingModelResolver.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QStandardPaths>
#include <QtCore/QTextStream>

namespace {

constexpr int kMaxParentLevels = 5;

}  // namespace

QStringList TrackingModelResolver::searchDirectories()
{
    const QString subdirectory = QStringLiteral("models/tracking");
    QStringList directories;
    const auto append = [&directories](const QString& path) {
        const QString cleaned = QDir::cleanPath(QDir::fromNativeSeparators(path));
        if (!directories.contains(cleaned)) {
            directories.append(cleaned);
        }
    };

    const QString environmentDirectory = qEnvironmentVariable("QGC_TRACKING_MODEL_DIR").trimmed();
    if (!environmentDirectory.isEmpty()) {
        append(environmentDirectory);
    }

    QDir cursor(QCoreApplication::applicationDirPath());
    append(cursor.filePath(subdirectory));
    for (int level = 0; level < kMaxParentLevels && cursor.cdUp(); ++level) {
        append(cursor.filePath(subdirectory));
    }

#ifdef QGC_TRACKING_SOURCE_MODEL_DIR
    append(QStringLiteral(QGC_TRACKING_SOURCE_MODEL_DIR));
#endif

    const QString dataDirectory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (!dataDirectory.isEmpty()) {
        append(QDir(dataDirectory).filePath(subdirectory));
    }
    return directories;
}

bool TrackingModelResolver::resolve(const QStringList& directories, TrackingModel& model, QString& errorString)
{
    model = TrackingModel();
    errorString.clear();

    for (const QString& directory : directories) {
        const QFileInfoList candidates =
            QDir(directory).entryInfoList({QStringLiteral("*.onnx")}, QDir::Files, QDir::Name | QDir::IgnoreCase);
        if (candidates.isEmpty()) {
            continue;
        }

        const QFileInfo& modelFile = candidates.first();
        const QString labelsPath =
            modelFile.dir().absoluteFilePath(modelFile.completeBaseName() + QStringLiteral(".labels.txt"));
        QStringList labels;
        if (!_readLabels(labelsPath, labels, errorString)) {
            return false;
        }
        model.modelPath = modelFile.absoluteFilePath();
        model.labels = labels;
        return true;
    }

    errorString =
        QStringLiteral("No object detection model (*.onnx) found in: %1").arg(directories.join(QStringLiteral(", ")));
    return false;
}

bool TrackingModelResolver::_readLabels(const QString& labelsPath, QStringList& labels, QString& errorString)
{
    QFile file(labelsPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        errorString = QStringLiteral("Cannot read label file %1: %2").arg(labelsPath, file.errorString());
        return false;
    }

    QTextStream stream(&file);
    while (!stream.atEnd()) {
        labels.append(stream.readLine().trimmed());
    }
    while (!labels.isEmpty() && labels.last().isEmpty()) {
        labels.removeLast();
    }

    if (labels.isEmpty()) {
        errorString = QStringLiteral("Label file %1 is empty").arg(labelsPath);
        return false;
    }
    // Skipping a blank line would silently shift every following class name.
    const qsizetype blankLine = labels.indexOf(QString());
    if (blankLine >= 0) {
        errorString = QStringLiteral("Label file %1 has no class name on line %2").arg(labelsPath).arg(blankLine + 1);
        return false;
    }
    return true;
}
