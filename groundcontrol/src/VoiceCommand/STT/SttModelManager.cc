#include "SttModelManager.h"

#include <QtCore/QCoreApplication>

#include "Fact.h"
#include "QGCLoggingCategory.h"
#include "SttEngineFactory.h"

QGC_LOGGING_CATEGORY(SttModelManagerLog, "VoiceCommand.SttModelManager")

Q_APPLICATION_STATIC(SttModelManager, _sttModelManager);

SttModelManager::SttModelManager(QObject* parent) : QObject(parent), _downloader(new SttModelDownloader(this))
{
    (void) connect(_downloader, &SttModelDownloader::modelDownloaded, this,
                   [this](const QString&, const QString& filePath) {
                       const bool hadModel = _modelAvailable;
                       refreshModels();
                       if (!hadModel && !filePath.isEmpty()) {
                           setSelectedModel(filePath);
                       }
                   });
    refreshModels();
}

SttModelManager* SttModelManager::instance()
{
    return _sttModelManager();
}

void SttModelManager::init(Fact* selectedModelFact)
{
    if (_selectedModelFact) {
        disconnect(_selectedModelFact, &Fact::rawValueChanged, this, &SttModelManager::_onSelectedModelFactChanged);
    }

    _selectedModelFact = selectedModelFact;

    if (_selectedModelFact) {
        _selectedModelName = _selectedModelFact->rawValue().toString().trimmed();
        (void) connect(_selectedModelFact, &Fact::rawValueChanged, this, &SttModelManager::_onSelectedModelFactChanged);
    }

    refreshModels();
}

QStringList SttModelManager::availableModels() const
{
    QStringList names;
    names.reserve(_discoveredModels.size());
    for (const SttModelDescriptor& desc : _discoveredModels) {
        names.append(desc.displayName);
    }
    return names;
}

QString SttModelManager::selectedModel() const
{
    return _selectedModelName;
}

void SttModelManager::setSelectedModel(const QString& modelIdOrName)
{
    const QString trimmed = modelIdOrName.trimmed();
    if (_selectedModelName == trimmed) {
        return;
    }

    _updateSelectedModel(trimmed);
}

int SttModelManager::selectedModelIndex() const
{
    return _selectedModelIndex;
}

void SttModelManager::setSelectedModelIndex(int index)
{
    if (index < 0 || index >= _discoveredModels.size()) {
        return;
    }
    setSelectedModel(_discoveredModels.at(index).id);
}

bool SttModelManager::isModelAvailable() const
{
    return _modelAvailable;
}

void SttModelManager::refreshModels()
{
    _discoveredModels = SttModelResolver::discoverModels(QString(), _searchOverrideDir, _isolateSearchToOverride);

    emit availableModelsChanged();
    _updateSelectedModel(_selectedModelName);
    if (_downloader) {
        _downloader->refreshCatalogStatus();
    }
}

SttConfig SttModelManager::currentResolvedConfig(int languageSettingIndex, bool useGpu) const
{
    return SttModelResolver::resolveConfig(languageSettingIndex, _selectedModelName, useGpu, QString(),
                                           _searchOverrideDir, _isolateSearchToOverride);
}

void SttModelManager::setSearchOverride(const QString& envDirOverride, bool isolateToOverrides)
{
    _searchOverrideDir = envDirOverride;
    _isolateSearchToOverride = isolateToOverrides;
    refreshModels();
}

void SttModelManager::_onSelectedModelFactChanged()
{
    if (!_selectedModelFact) {
        return;
    }

    setSelectedModel(_selectedModelFact->rawValue().toString());
}

void SttModelManager::_updateSelectedModel(const QString& requestedModel)
{
    const int matchedIdx = SttModelResolver::selectModelIndex(_discoveredModels, requestedModel);
    const QString resolvedId = matchedIdx >= 0 ? _discoveredModels.at(matchedIdx).id : QString();
    const bool available =
        matchedIdx >= 0 && SttEngineFactory::isEngineAvailable(_discoveredModels.at(matchedIdx).engineType);
    const bool availabilityChanged = (_modelAvailable != available);
    const bool nameChanged = (_selectedModelName != resolvedId);
    const bool indexChanged = (_selectedModelIndex != matchedIdx);

    _selectedModelName = resolvedId;
    _selectedModelIndex = matchedIdx;
    _modelAvailable = available;

    if (_selectedModelFact && _selectedModelFact->rawValue().toString() != _selectedModelName) {
        _selectedModelFact->setRawValue(_selectedModelName);
    }

    if (nameChanged) {
        emit selectedModelChanged(_selectedModelName);
    }
    if (indexChanged) {
        emit selectedModelIndexChanged(_selectedModelIndex);
    }
    if (availabilityChanged) {
        emit isModelAvailableChanged(available);
    }
}
