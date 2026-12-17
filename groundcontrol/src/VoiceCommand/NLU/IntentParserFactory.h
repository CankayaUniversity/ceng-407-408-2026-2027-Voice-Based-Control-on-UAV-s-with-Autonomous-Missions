#pragma once

#include <QtCore/QString>
#include <memory>

#include "IntentParserInterface.h"

struct NluModelDescriptor;

/// \brief Model-driven factory that resolves and instantiates the appropriate
/// IntentParserInterface implementation without exposing raw engine selection.
class IntentParserFactory
{
public:
    IntentParserFactory() = delete;

    /// Infers the required NLU engine family from a model file path, directory, or built-in identifier.
    static NluEngineType inferEngineTypeFromPath(const QString& modelPath);

    /// Creates a concrete IntentParserInterface instance for the specified engine type.
    static std::unique_ptr<IntentParserInterface> create(NluEngineType engineType);

    /// Infers the engine type from modelPath and creates the matching IntentParserInterface instance.
    static std::unique_ptr<IntentParserInterface> createForModelPath(const QString& modelPath);

    /// Creates the matching IntentParserInterface instance for a discovered model descriptor.
    static std::unique_ptr<IntentParserInterface> createForDescriptor(const NluModelDescriptor& descriptor);
};
