#include "SttEngineFactory.h"

#include <QtCore/QDir>
#include <QtCore/QFileInfo>

#include "QGCLoggingCategory.h"
#include "WhisperEngine.h"

#if defined(QGC_ENABLE_STT_CT2) && QGC_ENABLE_STT_CT2
#include "FasterWhisperEngine.h"
#endif

#ifdef QGC_ENABLE_STT_ONNX
#include "OnnxSttEngine.h"
#endif

QGC_LOGGING_CATEGORY(SttEngineFactoryLog, "VoiceCommand.SttEngineFactory")

bool SttEngineFactory::isCTranslate2ModelDirectory(const QString& directoryPath)
{
    const QString path = QDir::fromNativeSeparators(directoryPath.trimmed());
    if (path.isEmpty()) {
        return false;
    }

    const QDir dir(path);
    const auto isValidFile = [&dir](const QString& fileName) {
        const QFileInfo fileInfo(dir.filePath(fileName));
        return fileInfo.isFile() && fileInfo.isReadable() && fileInfo.size() > 0;
    };

    return isValidFile(QStringLiteral("model.bin")) && isValidFile(QStringLiteral("config.json")) &&
           (isValidFile(QStringLiteral("tokenizer.json")) || isValidFile(QStringLiteral("vocabulary.json")) ||
            isValidFile(QStringLiteral("vocabulary.txt")));
}

SttEngineType SttEngineFactory::inferEngineTypeFromPath(const QString& modelPath)
{
    const QString trimmed = QDir::fromNativeSeparators(modelPath.trimmed());
    if (trimmed.isEmpty()) {
        return SttEngineType::Whisper;
    }

    const QFileInfo info(trimmed);
    const QString fileName = info.fileName().toLower();
    const QString suffix = info.suffix().toLower();

    if (info.isDir() && isCTranslate2ModelDirectory(info.absoluteFilePath())) {
        return SttEngineType::CTranslate2;
    }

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

bool SttEngineFactory::isEngineAvailable(SttEngineType engineType)
{
    switch (engineType) {
        case SttEngineType::Whisper:
#ifdef QGC_ENABLE_STT_ONNX
        case SttEngineType::Onnx:
#endif
#if defined(QGC_ENABLE_STT_CT2) && QGC_ENABLE_STT_CT2
        case SttEngineType::CTranslate2:
#endif
            return true;
        default:
            return false;
    }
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
#if defined(QGC_ENABLE_STT_CT2) && QGC_ENABLE_STT_CT2
            return std::make_unique<FasterWhisperEngine>();
#else
            qCWarning(SttEngineFactoryLog)
                << "Requested STT engine type CTranslate2 requires building with QGC_ENABLE_STT_CT2=ON.";
            return nullptr;
#endif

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
