#include "NluModelResolver.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QSet>
#include <QtCore/QStandardPaths>
#include <algorithm>

#include "IntentParserFactory.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(NluModelResolverLog, "VoiceCommand.NluModelResolver")

namespace {

void appendUniqueNormalizedDir(QStringList& dirs, const QString& path)
{
    const QString trimmed = path.trimmed();
    if (trimmed.isEmpty()) {
        return;
    }

    const QString cleaned = QDir::cleanPath(QDir::fromNativeSeparators(trimmed));
    if (!cleaned.isEmpty() && !dirs.contains(cleaned)) {
        dirs.append(cleaned);
    }
}

QString engineTypeLabel(NluEngineType type)
{
    switch (type) {
        case NluEngineType::Deterministic:
            return QStringLiteral("Built-in");
        case NluEngineType::OnnxGliner:
            return QStringLiteral("GLiNER2 / ONNX");
        case NluEngineType::CTranslate2:
            return QStringLiteral("Seq2Seq / CTranslate2");
        case NluEngineType::LlamaCpp:
            return QStringLiteral("SLM / llama.cpp");
        case NluEngineType::Custom:
            return QStringLiteral("Custom");
    }
    return QStringLiteral("NLU");
}

QStringList inferSupportedLanguagesFromName(const QString& fileNameLower)
{
    if (fileNameLower.contains(QStringLiteral(".en.")) || fileNameLower.contains(QStringLiteral("-en-")) ||
        fileNameLower.contains(QStringLiteral("_en_")) || fileNameLower.endsWith(QStringLiteral("-en")) ||
        fileNameLower.endsWith(QStringLiteral("_en"))) {
        return {QStringLiteral("en")};
    }
    if (fileNameLower.contains(QStringLiteral(".tr.")) || fileNameLower.contains(QStringLiteral("-tr-")) ||
        fileNameLower.contains(QStringLiteral("_tr_")) || fileNameLower.endsWith(QStringLiteral("-tr")) ||
        fileNameLower.endsWith(QStringLiteral("_tr")) || fileNameLower.contains(QStringLiteral("turkish"))) {
        return {QStringLiteral("tr")};
    }
    return {QStringLiteral("en"), QStringLiteral("tr")};
}

bool dirHasNonEmptyWeightFile(const QDir& dir, const QString& fileName)
{
    const QFileInfo info(dir.filePath(fileName));
    return info.exists() && info.isFile() && info.size() > 0;
}

bool dirHasNonEmptySuffix(const QDir& dir, const QString& suffix)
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

bool isValidModelPackageDir(const QDir& dir)
{
    return dirHasNonEmptySuffix(dir, QStringLiteral("gguf")) ||
           dirHasNonEmptyWeightFile(dir, QStringLiteral("model.bin")) ||
           dirHasNonEmptySuffix(dir, QStringLiteral("onnx"));
}

}  // namespace

QString NluModelResolver::deterministicModelId()
{
    return QStringLiteral("deterministic");
}

NluModelDescriptor NluModelResolver::builtInDeterministicDescriptor()
{
    return {
        .id = deterministicModelId(),
        .displayName = QStringLiteral("DeterministicMatcher (Built-in)"),
        .absoluteFilePath = QString(),
        .supportedLanguages = {QStringLiteral("en"), QStringLiteral("tr")},
        .engineType = NluEngineType::Deterministic,
        .isBuiltIn = true,
    };
}

QString NluModelResolver::languageCodeFromSettingIndex(int languageIndex)
{
    switch (languageIndex) {
        case 1:
            return QStringLiteral("tr");
        case 0:
        default:
            return QStringLiteral("en");
    }
}

QStringList NluModelResolver::searchDirectories(const QString& appDirPathOverride, const QString& envDirOverride,
                                                bool isolateToOverrides)
{
    QStringList dirs;

    // Stage 1: QGC_NLU_MODEL_DIR environment variable
    const QString envDir = !envDirOverride.isEmpty()
                               ? envDirOverride
                               : (isolateToOverrides ? QString() : qEnvironmentVariable("QGC_NLU_MODEL_DIR"));
    if (!envDir.trimmed().isEmpty()) {
        appendUniqueNormalizedDir(dirs, envDir);
    }

    // Stage 2: Executable-relative directory (<applicationDirPath>/models/nlu)
    const QString appDir =
        !appDirPathOverride.isEmpty()
            ? appDirPathOverride
            : (isolateToOverrides
                   ? QString()
                   : (QCoreApplication::instance() ? QCoreApplication::applicationDirPath() : QString()));
    if (!appDir.isEmpty()) {
        appendUniqueNormalizedDir(dirs, QDir(appDir).filePath(QStringLiteral("models/nlu")));
    }

    // Stage 3: Build / Source-tree directory for un-installed Debug / IDE execution
    if (!appDir.isEmpty()) {
        QDir cursor(appDir);
        for (int depth = 0; depth < 5; ++depth) {
            if (!cursor.cdUp()) {
                break;
            }
            const QString candidate = cursor.filePath(QStringLiteral("models/nlu"));
            if (QFileInfo::exists(candidate)) {
                appendUniqueNormalizedDir(dirs, candidate);
            }
        }
    }
#ifdef QGC_NLU_SOURCE_MODEL_DIR
    if (!isolateToOverrides) {
        appendUniqueNormalizedDir(dirs, QStringLiteral(QGC_NLU_SOURCE_MODEL_DIR));
    }
#endif

    // Stage 4: OS application data directory
    if (!isolateToOverrides) {
        const QString appLocalData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
        if (!appLocalData.isEmpty()) {
            appendUniqueNormalizedDir(dirs, QDir(appLocalData).filePath(QStringLiteral("models/nlu")));
        }
    }

    return dirs;
}

bool NluModelResolver::inspectModelFileOrDir(const QString& path, NluModelDescriptor& outDescriptor)
{
    const QFileInfo info(QDir::fromNativeSeparators(path.trimmed()));
    if (!info.exists()) {
        return false;
    }

    const QString fileName = info.fileName();
    const QString lowerName = fileName.toLower();
    const QString suffix = info.suffix().toLower();

    if (info.isFile()) {
        if (suffix != QStringLiteral("onnx") && suffix != QStringLiteral("gguf")) {
            return false;
        }
        if (info.size() <= 0) {
            return false;
        }
    } else if (info.isDir()) {
        if (!isValidModelPackageDir(QDir(info.absoluteFilePath()))) {
            return false;
        }
    } else {
        return false;
    }

    const NluEngineType engineType = IntentParserFactory::inferEngineTypeFromPath(info.absoluteFilePath());
    if (engineType == NluEngineType::Custom || engineType == NluEngineType::Deterministic) {
        return false;
    }

    outDescriptor.id = fileName;
    outDescriptor.absoluteFilePath = info.absoluteFilePath();
    outDescriptor.engineType = engineType;
    outDescriptor.supportedLanguages = inferSupportedLanguagesFromName(lowerName);
    outDescriptor.displayName = QStringLiteral("%1 (%2)").arg(fileName, engineTypeLabel(engineType));
    outDescriptor.isBuiltIn = false;
    return true;
}

QList<NluModelDescriptor> NluModelResolver::discoverModels(const QString& appDirPathOverride,
                                                           const QString& envDirOverride, bool isolateToOverrides,
                                                           bool includeBuiltIn)
{
    QList<NluModelDescriptor> discovered;
    QSet<QString> seenModelIds;

    if (includeBuiltIn) {
        const NluModelDescriptor builtIn = builtInDeterministicDescriptor();
        discovered.append(builtIn);
        seenModelIds.insert(builtIn.id.toLower());
    }

    const QStringList dirs = searchDirectories(appDirPathOverride, envDirOverride, isolateToOverrides);
    for (const QString& dirPath : dirs) {
        const QDir dir(dirPath);
        if (!dir.exists()) {
            continue;
        }

        const QFileInfoList entries =
            dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase);
        for (const QFileInfo& entry : entries) {
            NluModelDescriptor desc;
            if (!inspectModelFileOrDir(entry.absoluteFilePath(), desc)) {
                continue;
            }

            const QString key = desc.id.toLower();
            if (!seenModelIds.contains(key)) {
                seenModelIds.insert(key);
                discovered.append(desc);
            }
        }
    }

    return discovered;
}

bool NluModelResolver::resolveModel(const QString& selectedModelIdOrName, const QString& languageCode,
                                    NluModelDescriptor& outDescriptor, const QString& appDirPathOverride,
                                    const QString& envDirOverride, bool isolateToOverrides, bool includeBuiltIn)
{
    const QList<NluModelDescriptor> models =
        discoverModels(appDirPathOverride, envDirOverride, isolateToOverrides, includeBuiltIn);
    if (models.isEmpty()) {
        return false;
    }

    const QString requested = selectedModelIdOrName.trimmed();
    if (!requested.isEmpty()) {
        const QString normalizedRequested = QDir::fromNativeSeparators(requested);
        for (const NluModelDescriptor& desc : models) {
            const bool matchesPath = !desc.absoluteFilePath.isEmpty() &&
                                     desc.absoluteFilePath.compare(normalizedRequested, Qt::CaseInsensitive) == 0;
            if (desc.id.compare(requested, Qt::CaseInsensitive) == 0 ||
                desc.displayName.compare(requested, Qt::CaseInsensitive) == 0 || matchesPath) {
                outDescriptor = desc;
                return true;
            }
        }
    }

    // Prefer built-in DeterministicMatcher as zero-dependency fallback when enabled
    if (includeBuiltIn) {
        for (const NluModelDescriptor& desc : models) {
            if (desc.isBuiltIn) {
                outDescriptor = desc;
                return true;
            }
        }
    }

    // Otherwise fall back to preferred model supporting the requested language
    for (const NluModelDescriptor& desc : models) {
        if (desc.supportedLanguages.contains(languageCode)) {
            outDescriptor = desc;
            return true;
        }
    }

    outDescriptor = models.first();
    return true;
}

NluConfig NluModelResolver::resolveConfig(int languageSettingIndex, const QString& selectedModelIdOrName, bool useGpu,
                                          float confidenceThreshold, const QString& appDirPathOverride,
                                          const QString& envDirOverride, bool isolateToOverrides)
{
    NluConfig cfg;
    cfg.language = languageCodeFromSettingIndex(languageSettingIndex);
    cfg.useGpu = useGpu;
    cfg.confidenceThreshold = std::clamp(confidenceThreshold, 0.0f, 1.0f);

    NluModelDescriptor resolvedDesc;
    if (resolveModel(selectedModelIdOrName, cfg.language, resolvedDesc, appDirPathOverride, envDirOverride,
                     isolateToOverrides, true)) {
        cfg.modelPath = resolvedDesc.absoluteFilePath;
    }

    return cfg;
}
