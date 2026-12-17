#include "SttEngineFactory.h"

#include <QtCore/QDir>
#include <QtCore/QFileInfo>

#include "QGCLoggingCategory.h"
#include "WhisperEngine.h"

#ifdef QGC_ENABLE_STT_ONNX
#include "OnnxSttEngine.h"
#endif

QGC_LOGGING_CATEGORY(SttEngineFactoryLog, "VoiceCommand.SttEngineFactory")

bool SttEngineFactory::isCTranslate2ModelDirectory(const QString& directoryPath)
{
    if (directoryPath.trimmed().isEmpty())
        return false;

    const QDir dir(directoryPath);

    if (!dir.exists())
        return false;

    const auto isValidFile = [&dir](const QString& fileName) {
        const QFileInfo fileInfo(dir.filePath(fileName));
        return fileInfo.isFile() && fileInfo.isReadable() && fileInfo.size() > 0;
    };
    const bool hasModel = isValidFile(QStringLiteral("model.bin"));

    const bool hasConfig = isValidFile(QStringLiteral("config.json"));

    const bool hasTokenizer = isValidFile(QStringLiteral("tokenizer.json")) ||
                              isValidFile(QStringLiteral("vocabulary.json")) ||
                              isValidFile(QStringLiteral("vocabulary.txt"));

    return hasModel && hasConfig && hasTokenizer;
}

SttEngineType SttEngineFactory::inferEngineTypeFromPath(const QString& modelPath)
{
    const QString trimmed = modelPath.trimmed();
    if (trimmed.isEmpty()) {
        return SttEngineType::Whisper;
    }

    const QFileInfo info(trimmed);
    const QString fileName = info.fileName().toLower();
    const QString suffix = info.suffix().toLower();

    if (info.isDir() && isCTranslate2ModelDirectory(info.absoluteFilePath()))
        return SttEngineType::CTranslate2;

    if (suffix == QStringLiteral("onnx") || fileName.contains(QStringLiteral("onnx"))) {
        return SttEngineType::Onnx;
    }

    if (info.isDir()) {
        const QDir dir(trimmed);
        if (dir.exists(QStringLiteral("am/final.mdl")) || dir.exists(QStringLiteral("final.mdl")) ||
            fileName.startsWith(QStringLiteral("vosk-model"))) {
            return SttEngineType::Vosk;
        }
        if (dir.exists(QStringLiteral("tokens.txt")) || dir.exists(QStringLiteral("manifest.json")) ||
            dir.exists(QStringLiteral("stt_manifest.json"))) {
            return SttEngineType::Onnx;
        }
    }

    if (fileName.startsWith(QStringLiteral("vosk-model"))) {
        return SttEngineType::Vosk;
    }

    return SttEngineType::Whisper;
}

std::unique_ptr<SpeechToTextInterface> SttEngineFactory::create(SttEngineType engineType)
{
    switch (engineType) {
        case SttEngineType::Whisper:
            return std::make_unique<WhisperEngine>();
        case SttEngineType::Onnx:
#ifdef QGC_ENABLE_STT_ONNX
            return std::make_unique<OnnxSttEngine>();
#else
            qCWarning(SttEngineFactoryLog)
                << "Requested STT engine type Onnx requires building with QGC_ENABLE_STT_ONNX=ON.";
            return nullptr;
#endif
        case SttEngineType::CTranslate2:
            qCWarning(SttEngineFactoryLog) << "Requested STT engine type CTranslate2 is not yet implemented.";
            return nullptr;

        case SttEngineType::Vosk:
        case SttEngineType::Custom:
            qCWarning(SttEngineFactoryLog)
                << "Requested STT engine type" << static_cast<int>(engineType) << "is not yet registered.";
            return nullptr;
    }

    return nullptr;
}

std::unique_ptr<SpeechToTextInterface> SttEngineFactory::createForModelPath(const QString& modelPath)
{
    const SttEngineType inferredType = inferEngineTypeFromPath(modelPath);
    return create(inferredType);
}
