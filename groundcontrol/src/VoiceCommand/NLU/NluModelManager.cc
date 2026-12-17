#include "NluModelManager.h"

#include <QtCore/QCoreApplication>
#include <algorithm>

#include "Fact.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(NluModelManagerLog, "VoiceCommand.NluModelManager")

Q_APPLICATION_STATIC(NluModelManager, _nluModelManager);

NluModelManager::NluModelManager(QObject* parent) : QObject(parent)
{
    refreshModels();
}

NluModelManager* NluModelManager::instance()
{
    return _nluModelManager();
}

void NluModelManager::init(Fact* selectedModelFact)
{
    if (_selectedModelFact) {
        disconnect(_selectedModelFact, &Fact::rawValueChanged, this, &NluModelManager::_onSelectedModelFactChanged);
    }

    _selectedModelFact = selectedModelFact;

    if (_selectedModelFact) {
        _selectedModelName = _selectedModelFact->rawValue().toString().trimmed();
        (void) connect(_selectedModelFact, &Fact::rawValueChanged, this, &NluModelManager::_onSelectedModelFactChanged);
    }

    refreshModels();
}

QStringList NluModelManager::availableModels() const
{
    QStringList names;
    names.reserve(_discoveredModels.size());
    for (const NluModelDescriptor& desc : _discoveredModels) {
        names.append(desc.displayName);
    }
    return names;
}

QString NluModelManager::selectedModel() const
{
    return _selectedModelName;
}

void NluModelManager::setSelectedModel(const QString& modelIdOrName)
{
    const QString trimmed = modelIdOrName.trimmed();
    if (_selectedModelName == trimmed) {
        return;
    }

    const QString previousName = _selectedModelName;
    _selectedModelName = trimmed;
    _updateSelectedModel(previousName);
}

int NluModelManager::selectedModelIndex() const
{
    return _selectedModelIndex;
}

void NluModelManager::setSelectedModelIndex(int index)
{
    if (index < 0 || index >= _discoveredModels.size()) {
        return;
    }
    setSelectedModel(_discoveredModels.at(index).id);
}

bool NluModelManager::isModelAvailable() const
{
    return !_discoveredModels.isEmpty();
}

bool NluModelManager::isSelectedModelBuiltIn() const
{
    if (_selectedModelIndex < 0 || _selectedModelIndex >= _discoveredModels.size()) {
        return true;
    }
    return _discoveredModels.at(_selectedModelIndex).isBuiltIn;
}

void NluModelManager::refreshModels()
{
    const bool prevAvailable = isModelAvailable();

    _discoveredModels =
        NluModelResolver::discoverModels(QString(), _searchOverrideDir, _isolateSearchToOverride, true);

    emit availableModelsChanged();
    _updateSelectedModel(_selectedModelName);

    if (prevAvailable != isModelAvailable()) {
        emit isModelAvailableChanged(isModelAvailable());
    }
}

NluConfig NluModelManager::currentResolvedConfig(int languageSettingIndex, bool useGpu, float confidenceThreshold) const
{
    return NluModelResolver::resolveConfig(languageSettingIndex, _selectedModelName, useGpu, confidenceThreshold,
                                           QString(), _searchOverrideDir, _isolateSearchToOverride);
}

void NluModelManager::setSearchOverride(const QString& envDirOverride, bool isolateToOverrides)
{
    _searchOverrideDir = envDirOverride;
    _isolateSearchToOverride = isolateToOverrides;
    refreshModels();
}

void NluModelManager::_onSelectedModelFactChanged()
{
    if (!_selectedModelFact) {
        return;
    }

    const QString newModel = _selectedModelFact->rawValue().toString().trimmed();
    if (newModel != _selectedModelName) {
        const QString previousName = _selectedModelName;
        _selectedModelName = newModel;
        _updateSelectedModel(previousName);
    }
}

void NluModelManager::_updateSelectedModel(const QString& previousSelectedName)
{
    if (_discoveredModels.isEmpty()) {
        const bool nameChanged = !previousSelectedName.isEmpty();
        _selectedModelName.clear();

        if (_selectedModelFact && !_selectedModelFact->rawValue().toString().isEmpty()) {
            _selectedModelFact->setRawValue(QString());
        }

        if (_selectedModelIndex != -1) {
            _selectedModelIndex = -1;
            emit selectedModelIndexChanged(_selectedModelIndex);
        }

        if (nameChanged) {
            emit selectedModelChanged(_selectedModelName);
        }
        return;
    }

    int matchedIdx = -1;
    if (!_selectedModelName.isEmpty()) {
        for (int i = 0; i < _discoveredModels.size(); ++i) {
            const NluModelDescriptor& desc = _discoveredModels.at(i);
            if (desc.id.compare(_selectedModelName, Qt::CaseInsensitive) == 0 ||
                desc.displayName.compare(_selectedModelName, Qt::CaseInsensitive) == 0) {
                matchedIdx = i;
                break;
            }
        }
    }

    matchedIdx = std::max(matchedIdx, 0);

    const QString resolvedId = _discoveredModels.at(matchedIdx).id;
    const bool nameChanged = (previousSelectedName != resolvedId);
    const bool indexChanged = (_selectedModelIndex != matchedIdx);

    _selectedModelName = resolvedId;
    _selectedModelIndex = matchedIdx;

    if (_selectedModelFact && _selectedModelFact->rawValue().toString() != _selectedModelName) {
        _selectedModelFact->setRawValue(_selectedModelName);
    }

    if (nameChanged) {
        emit selectedModelChanged(_selectedModelName);
    }
    if (indexChanged) {
        emit selectedModelIndexChanged(_selectedModelIndex);
    }
}
