#pragma once

#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include "IntentParserInterface.h"

/// \brief Metadata descriptor for a dynamically discovered local NLU model or built-in matcher.
struct NluModelDescriptor
{
    QString id;                                               ///< Built-in ID or file/directory name on disk
    QString displayName;                                      ///< Human-readable label shown in Settings ComboBox
    QString absoluteFilePath;                                 ///< Resolved absolute path on disk (empty if built-in)
    QStringList supportedLanguages;                           ///< Inferred language support ("en", "tr")
    NluEngineType engineType = NluEngineType::Deterministic;  ///< Automatically inferred runtime engine type
    bool isBuiltIn = false;                                   ///< True for built-in DeterministicMatcher fallback
};

/// \brief Stateless cross-platform & Debug NLU model scanner and path resolver.
///
/// Scans the 4-stage search cascade for valid NLU model files/directories:
///   1. QGC_NLU_MODEL_DIR environment variable
///   2. Executable-relative directory (<applicationDirPath>/models/nlu)
///   3. Build/Source-tree directory
///   4. OS application data directory
class NluModelResolver
{
public:
    NluModelResolver() = delete;

    /// Canonical identifier for the built-in DeterministicMatcher fallback.
    static QString deterministicModelId();

    /// Descriptor for the built-in DeterministicMatcher fallback.
    static NluModelDescriptor builtInDeterministicDescriptor();

    /// Maps VoiceCommandSettings language index (0=English, 1=Turkish) to ISO code ("en", "tr").
    static QString languageCodeFromSettingIndex(int languageIndex);

    /// Returns the ordered list of candidate search directories.
    static QStringList searchDirectories(const QString& appDirPathOverride = QString(),
                                         const QString& envDirOverride = QString(), bool isolateToOverrides = false);

    /// Validates and builds a NluModelDescriptor for a single model file or package directory on disk.
    static bool inspectModelFileOrDir(const QString& path, NluModelDescriptor& outDescriptor);

    /// Scans all search directories in priority order and returns discovered NLU models.
    /// Deduplicates by filename so higher-priority directories shadow lower-priority ones.
    static QList<NluModelDescriptor> discoverModels(const QString& appDirPathOverride = QString(),
                                                    const QString& envDirOverride = QString(),
                                                    bool isolateToOverrides = false, bool includeBuiltIn = true);

    /// Resolves the matching model descriptor for the requested model ID/name/path (or fallback).
    static bool resolveModel(const QString& selectedModelIdOrName, const QString& languageCode,
                             NluModelDescriptor& outDescriptor, const QString& appDirPathOverride = QString(),
                             const QString& envDirOverride = QString(), bool isolateToOverrides = false,
                             bool includeBuiltIn = true);

    /// Resolves a complete NluConfig ready for IntentParserInterface::initialize().
    static NluConfig resolveConfig(int languageSettingIndex, const QString& selectedModelIdOrName, bool useGpu,
                                   float confidenceThreshold = 0.5f, const QString& appDirPathOverride = QString(),
                                   const QString& envDirOverride = QString(), bool isolateToOverrides = false);
};
