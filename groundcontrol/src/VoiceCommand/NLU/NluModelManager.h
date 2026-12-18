#pragma once

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtQmlIntegration/QtQmlIntegration>

#include "NLU/NluModelResolver.h"

class Fact;

/// \brief NluModelManager manages discovered NLU models, active selection,
/// Settings Fact persistence, and built-in DeterministicMatcher fallback state.
class NluModelManager : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(NluModelManager)
    QML_ELEMENT
    QML_UNCREATABLE("")

    Q_PROPERTY(QStringList availableModels READ availableModels NOTIFY availableModelsChanged)
    Q_PROPERTY(QString selectedModel READ selectedModel WRITE setSelectedModel NOTIFY selectedModelChanged)
    Q_PROPERTY(
        int selectedModelIndex READ selectedModelIndex WRITE setSelectedModelIndex NOTIFY selectedModelIndexChanged)
    Q_PROPERTY(bool isModelAvailable READ isModelAvailable NOTIFY isModelAvailableChanged)
    Q_PROPERTY(bool isSelectedModelBuiltIn READ isSelectedModelBuiltIn NOTIFY selectedModelChanged)

public:
    explicit NluModelManager(QObject* parent = nullptr);
    ~NluModelManager() override = default;

    static NluModelManager* instance();

    /// Initializes Fact bindings for selected model, then refreshes models.
    void init(Fact* selectedModelFact = nullptr);

    /// Human-readable display names of discovered NLU models (including built-in DeterministicMatcher).
    QStringList availableModels() const;

    /// Currently selected NLU model identifier/filename.
    QString selectedModel() const;
    void setSelectedModel(const QString& modelIdOrName);

    /// Index of the selected model in availableModels (-1 if empty).
    int selectedModelIndex() const;
    void setSelectedModelIndex(int index);

    /// True if at least one NLU parser option is available (always true with built-in fallback).
    bool isModelAvailable() const;

    /// True if the currently selected model is the built-in DeterministicMatcher.
    bool isSelectedModelBuiltIn() const;

    /// Re-scans models/nlu/ via NluModelResolver and updates selection/availability.
    Q_INVOKABLE void refreshModels();

    /// Resolves the active NluConfig for the current selection and given language/GPU/threshold settings.
    NluConfig currentResolvedConfig(int languageSettingIndex, bool useGpu, float confidenceThreshold) const;

    /// Test helper to override/isolate the model search directory.
    void setSearchOverride(const QString& envDirOverride, bool isolateToOverrides = true);

signals:
    void availableModelsChanged();
    void selectedModelChanged(const QString& model);
    void selectedModelIndexChanged(int index);
    void isModelAvailableChanged(bool available);

private slots:
    void _onSelectedModelFactChanged();

private:
    void _updateSelectedModel(const QString& previousSelectedName);

    QPointer<Fact> _selectedModelFact;

    QString _selectedModelName;
    QList<NluModelDescriptor> _discoveredModels;
    int _selectedModelIndex = -1;

    QString _searchOverrideDir;
    bool _isolateSearchToOverride = false;
};
