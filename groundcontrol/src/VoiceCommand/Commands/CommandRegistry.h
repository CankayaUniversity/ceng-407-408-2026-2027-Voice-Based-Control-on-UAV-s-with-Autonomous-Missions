#pragma once

#include <QtCore/QMutex>
#include <map>

#include "VoiceCommandFactory.h"

/// Thread-safe singleton mapping VoiceCommandAction values to command builder callbacks.
class CommandRegistry
{
public:
    /// Returns the global CommandRegistry singleton pre-populated with Phase 1 commands.
    static CommandRegistry& instance();

    /// Registers a builder for action if non-null and not already registered; returns true on insertion.
    bool registerBuilder(VoiceCommandAction action, VoiceCommandFactory::Builder builder);

    /// Looks up the registered builder for action, or returns an empty callback if unsupported.
    VoiceCommandFactory::Builder builderFor(VoiceCommandAction action);

private:
    /// Registers all built-in Phase 1 voice commands.
    CommandRegistry();
    CommandRegistry(const CommandRegistry&) = delete;
    CommandRegistry& operator=(const CommandRegistry&) = delete;

    /// Guards concurrent reads and registrations on _builders.
    QMutex _mutex;

    /// Registered factory callbacks keyed by VoiceCommandAction.
    std::map<VoiceCommandAction, VoiceCommandFactory::Builder> _builders;
};
