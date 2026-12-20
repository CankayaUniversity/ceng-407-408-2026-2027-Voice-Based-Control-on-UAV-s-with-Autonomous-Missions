#include "IntentParserFactory.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <algorithm>
#include <optional>

#include "DeterministicMatcher.h"
#ifdef QGC_ENABLE_NLU_ONNX
#include "Gliner2IntentParser.h"
#endif
#include "NluModelResolver.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(IntentParserFactoryLog, "VoiceCommand.IntentParserFactory")

namespace {

bool hasNonEmptyFile(const QDir& dir, const QString& fileName)
{
    const QFileInfo info(dir.filePath(fileName));
    return info.exists() && info.isFile() && info.size() > 0;
}

bool hasNonEmptyFileWithSuffix(const QDir& dir, const QString& suffix)
{
    const QString pattern = QStringLiteral("*.") + suffix;
    const QFileInfoList entries = dir.entryInfoList({pattern}, QDir::Files | QDir::NoDotAndDotDot);

    for (const QFileInfo& entry : entries) {
        if (entry.size() > 0) {
            return true;
        }
    }

    return false;
}

std::optional<NluEngineType> parseManifestEngine(const QDir& dir)
{
    for (const QString& manifestName : {QStringLiteral("nlu_manifest.json"), QStringLiteral("manifest.json")}) {
        const QString manifestPath = dir.filePath(manifestName);
        if (!QFileInfo::exists(manifestPath)) {
            continue;
        }

        QFile file(manifestPath);
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }

        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        if (!doc.isObject()) {
            continue;
        }

        const QJsonObject obj = doc.object();
        QString rawEngine = obj.value(QStringLiteral("backend")).toString().trimmed().toLower();

        if (rawEngine.isEmpty()) {
            rawEngine = obj.value(QStringLiteral("engine")).toString().trimmed().toLower();
        }

        if (rawEngine.isEmpty()) {
            continue;
        }

        if (rawEngine == QStringLiteral("onnx") || rawEngine == QStringLiteral("gliner") ||
            rawEngine == QStringLiteral("gliner2")) {
            return NluEngineType::OnnxGliner;
        }

        if (rawEngine == QStringLiteral("ct2") || rawEngine == QStringLiteral("ctranslate2") ||
            rawEngine == QStringLiteral("seq2seq")) {
            return NluEngineType::CTranslate2;
        }

        if (rawEngine == QStringLiteral("llama") || rawEngine == QStringLiteral("llama.cpp") ||
            rawEngine == QStringLiteral("gguf") || rawEngine == QStringLiteral("slm")) {
            return NluEngineType::LlamaCpp;
        }

        if (rawEngine == QStringLiteral("deterministic")) {
            return NluEngineType::Deterministic;
        }
    }

    return std::nullopt;
}

NluEngineType inferEngineFromNameHint(const QString& lowerName)
{
    if (lowerName.contains(QStringLiteral("ctranslate2")) || lowerName.contains(QStringLiteral("ct2")) ||
        lowerName.contains(QStringLiteral("seq2seq"))) {
        return NluEngineType::CTranslate2;
    }

    if (lowerName.contains(QStringLiteral("gguf")) || lowerName.contains(QStringLiteral("llama"))) {
        return NluEngineType::LlamaCpp;
    }

    if (lowerName.contains(QStringLiteral("onnx")) || lowerName.contains(QStringLiteral("gliner"))) {
        return NluEngineType::OnnxGliner;
    }

    return NluEngineType::Custom;
}

}  // namespace

NluEngineType IntentParserFactory::inferEngineTypeFromPath(const QString& modelPath)
{
    const QString trimmed = modelPath.trimmed();
    const QString lowerTrimmed = trimmed.toLower();

    if (trimmed.isEmpty() || lowerTrimmed == QStringLiteral("deterministic") ||
        lowerTrimmed == QStringLiteral("deterministicmatcher")) {
        return NluEngineType::Deterministic;
    }

    const QFileInfo info(QDir::fromNativeSeparators(trimmed));
    const QString lowerName = info.fileName().toLower();
    const QString suffix = info.suffix().toLower();

    if (info.isDir()) {
        const QDir dir(info.absoluteFilePath());
        if (const auto manifestType = parseManifestEngine(dir); manifestType.has_value()) {
            return *manifestType;
        }

        if (hasNonEmptyFileWithSuffix(dir, QStringLiteral("gguf"))) {
            return NluEngineType::LlamaCpp;
        }

        if (hasNonEmptyFile(dir, QStringLiteral("model.bin"))) {
            return NluEngineType::CTranslate2;
        }

        if (hasNonEmptyFileWithSuffix(dir, QStringLiteral("onnx"))) {
            return NluEngineType::OnnxGliner;
        }

        return inferEngineFromNameHint(lowerName);
    }

    if (suffix == QStringLiteral("gguf")) {
        return NluEngineType::LlamaCpp;
    }

    if (suffix == QStringLiteral("onnx")) {
        return NluEngineType::OnnxGliner;
    }

    return inferEngineFromNameHint(lowerName);
}

std::unique_ptr<IntentParserInterface> IntentParserFactory::create(NluEngineType engineType)
{
    switch (engineType) {
        case NluEngineType::Deterministic:
            return std::make_unique<DeterministicMatcher>();

        case NluEngineType::OnnxGliner:
#ifdef QGC_ENABLE_NLU_ONNX
            return std::make_unique<Gliner2IntentParser>();
#else
            qCWarning(IntentParserFactoryLog)
                << "Requested NLU engine type OnnxGliner is unavailable; rebuild with -DQGC_ENABLE_NLU_ONNX=ON.";

            return nullptr;
#endif

        case NluEngineType::CTranslate2:
            qCWarning(IntentParserFactoryLog)
                << "Requested NLU engine type CTranslate2 is not yet registered; backend implementation is pending.";

            return nullptr;

        case NluEngineType::LlamaCpp:
            qCWarning(IntentParserFactoryLog)
                << "Requested NLU engine type LlamaCpp is not yet registered; backend implementation is pending.";

            return nullptr;

        case NluEngineType::Custom:
            qCWarning(IntentParserFactoryLog)
                << "Requested NLU engine type Custom cannot be instantiated by IntentParserFactory.";

            return nullptr;
    }

    return nullptr;
}

std::unique_ptr<IntentParserInterface> IntentParserFactory::createForModelPath(const QString& modelPath)
{
    return create(inferEngineTypeFromPath(modelPath));
}

std::unique_ptr<IntentParserInterface> IntentParserFactory::createForDescriptor(const NluModelDescriptor& descriptor)
{
    return create(descriptor.engineType);
}
